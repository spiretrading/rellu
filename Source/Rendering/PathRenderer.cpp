#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <future>
#include <stdexcept>
#include <thread>
#include <unordered_set>
#include <vector>
#include <QByteArray>
#include <QMatrix4x4>
#include "Rellu/Rendering/PathRenderer.hpp"
#include "Rellu/Rendering/Shaders.hpp"

using namespace Rellu;

namespace {
  const auto CORNERS = std::array<float, 8>({0, 0, 1, 0, 0, 1, 1, 1});
  const auto UNIFORMS_SIZE = static_cast<int>(sizeof(PlanUniforms));
  const auto MINIMUM_ATLAS_HEIGHT = 16;
  const auto MINIMUM_STRIPS_SIZE = 4096 * sizeof(Strip);
  const auto MINIMUM_UNIFORM_COUNT = 16;
  const auto MAXIMUM_SPARE_AREA = 24LL * 1024 * 1024;
  const auto MAXIMUM_SPARE_IMAGE_AREA = 32LL * 1024 * 1024;
  const auto DOWNSAMPLE_BLOCK_ROWS = 32;
  const auto PARALLEL_DOWNSAMPLE_AREA = 256 * 256;

  void create(auto& resource) {
    if(!resource.create()) {
      throw std::runtime_error("Unable to create a graphics resource.");
    }
  }

  auto make_layout() {
    auto layout = QRhiVertexInputLayout();
    layout.setBindings({QRhiVertexInputBinding(2 * sizeof(float)),
      QRhiVertexInputBinding(
        sizeof(Strip), QRhiVertexInputBinding::PerInstance)});
    layout.setAttributes({
      QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float2, 0),
      QRhiVertexInputAttribute(1, 1, QRhiVertexInputAttribute::Float4,
        offsetof(Strip, m_x)),
      QRhiVertexInputAttribute(1, 2, QRhiVertexInputAttribute::Half4,
        offsetof(Strip, m_color)),
      QRhiVertexInputAttribute(1, 3, QRhiVertexInputAttribute::Float3,
        offsetof(Strip, m_column))});
    return layout;
  }

  auto make_blend(PlanPipeline pipeline) {
    auto blend = QRhiGraphicsPipeline::TargetBlend();
    if(pipeline == PlanPipeline::OVER || pipeline == PlanPipeline::SOLID) {
      blend.enable = true;
      blend.srcColor = QRhiGraphicsPipeline::One;
      blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      blend.srcAlpha = QRhiGraphicsPipeline::One;
      blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    }
    return blend;
  }

  auto get_fragment_shader(PlanPipeline pipeline) {
    if(pipeline == PlanPipeline::SOLID) {
      return "solid.frag";
    } else if(pipeline == PlanPipeline::BLEND) {
      return "blend.frag";
    } else if(pipeline == PlanPipeline::BLUR) {
      return "blur.frag";
    }
    return "strip.frag";
  }

  auto make_pipeline(QRhi& rhi, PlanPipeline pipeline,
      QRhiShaderResourceBindings& layout,
      QRhiRenderPassDescriptor& descriptor, int sample_count,
      bool is_scissored = false) {
    auto result = std::unique_ptr<QRhiGraphicsPipeline>(
      rhi.newGraphicsPipeline());
    if(is_scissored) {
      result->setFlags(QRhiGraphicsPipeline::UsesScissor);
    }
    result->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    result->setTargetBlends({make_blend(pipeline)});
    result->setShaderStages({
      QRhiShaderStage(QRhiShaderStage::Vertex, load_shader(
      pipeline == PlanPipeline::SOLID ? "solid.vert" : "strip.vert")),
      QRhiShaderStage(QRhiShaderStage::Fragment,
        load_shader(get_fragment_shader(pipeline)))});
    result->setVertexInputLayout(make_layout());
    result->setShaderResourceBindings(&layout);
    result->setRenderPassDescriptor(&descriptor);
    result->setSampleCount(sample_count);
    create(*result);
    return result;
  }

  QImage to_upload(const QImage& image, int limit) {
    auto converted =
      image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    if(converted.width() > limit || converted.height() > limit) {
      converted = converted.scaled(QSize(limit, limit), Qt::KeepAspectRatio,
        Qt::SmoothTransformation);
    }
    return converted;
  }

  int get_taps(int size) {
    if(size == 1) {
      return 1;
    } else if(size & 1) {
      return 3;
    }
    return 2;
  }

  constexpr int get_weight(int taps, int index) {
    if(taps == 3 && index == 1) {
      return 2;
    }
    return 1;
  }

  template<int Columns, int Rows>
  void downsample_rows(const QImage& source, uchar* bits, qsizetype stride,
      int width, int first, int last) {
    constexpr auto SHIFT =
      (Columns == 3 ? 2 : Columns - 1) + (Rows == 3 ? 2 : Rows - 1);
    for(auto y = first; y != last; ++y) {
      auto output = bits + y * stride;
      auto inputs = std::array<const uchar*, Rows>();
      for(auto j = 0; j != Rows; ++j) {
        inputs[j] = source.constScanLine(2 * y + j);
      }
      for(auto x = 0; x != width; ++x) {
        auto sum = std::array<int, 4>();
        for(auto j = 0; j != Rows; ++j) {
          for(auto i = 0; i != Columns; ++i) {
            auto weight = get_weight(Rows, j) * get_weight(Columns, i);
            auto pixel = inputs[j] + 4 * (2 * x + i);
            for(auto channel = 0; channel != 4; ++channel) {
              sum[channel] += weight * pixel[channel];
            }
          }
        }
        for(auto channel = 0; channel != 4; ++channel) {
          output[4 * x + channel] = static_cast<uchar>(sum[channel] >> SHIFT);
        }
      }
    }
  }

  template<int Columns>
  void downsample_rows(const QImage& source, uchar* bits, qsizetype stride,
      int width, int first, int last) {
    auto rows = get_taps(source.height());
    if(rows == 1) {
      downsample_rows<Columns, 1>(source, bits, stride, width, first, last);
    } else if(rows == 2) {
      downsample_rows<Columns, 2>(source, bits, stride, width, first, last);
    } else {
      downsample_rows<Columns, 3>(source, bits, stride, width, first, last);
    }
  }

  void downsample_rows(const QImage& source, uchar* bits, qsizetype stride,
      int width, int first, int last) {
    auto columns = get_taps(source.width());
    if(columns == 1) {
      downsample_rows<1>(source, bits, stride, width, first, last);
    } else if(columns == 2) {
      downsample_rows<2>(source, bits, stride, width, first, last);
    } else {
      downsample_rows<3>(source, bits, stride, width, first, last);
    }
  }

  QImage downsample(const QImage& source) {
    auto result = QImage(std::max(1, source.width() >> 1),
      std::max(1, source.height() >> 1),
      QImage::Format_RGBA8888_Premultiplied);
    auto width = result.width();
    auto height = result.height();
    auto bits = result.bits();
    auto stride = result.bytesPerLine();
    auto threads = static_cast<int>(std::thread::hardware_concurrency());
    if(width * height < PARALLEL_DOWNSAMPLE_AREA || threads < 2) {
      downsample_rows(source, bits, stride, width, 0, height);
      return result;
    }
    auto blocks = (height + DOWNSAMPLE_BLOCK_ROWS - 1) / DOWNSAMPLE_BLOCK_ROWS;
    auto next = std::atomic<int>(0);
    auto work = [&] {
      for(auto block = next++; block < blocks; block = next++) {
        auto first = block * DOWNSAMPLE_BLOCK_ROWS;
        downsample_rows(source, bits, stride, width, first,
          std::min(height, first + DOWNSAMPLE_BLOCK_ROWS));
      }
    };
    auto workers = std::vector<std::future<void>>();
    for(auto i = 1; i < std::min(blocks, threads); ++i) {
      workers.push_back(std::async(std::launch::async, work));
    }
    work();
    for(auto& worker : workers) {
      worker.get();
    }
    return result;
  }

  QRhiTextureUploadDescription make_mipmaps(const QImage& image) {
    auto entries = std::vector<QRhiTextureUploadEntry>();
    auto level = image;
    auto index = 0;
    entries.emplace_back(
      0, index, QRhiTextureSubresourceUploadDescription(level));
    while(level.width() > 1 || level.height() > 1) {
      level = downsample(level);
      ++index;
      entries.emplace_back(
        0, index, QRhiTextureSubresourceUploadDescription(level));
    }
    auto description = QRhiTextureUploadDescription();
    description.setEntries(entries.begin(), entries.end());
    return description;
  }
}

PathRenderer::PathRenderer()
  : m_rhi(nullptr),
    m_images(std::make_shared<ImageStore>()),
    m_preparations(0),
    m_uniform_stride(0),
    m_is_corners_uploaded(false) {}

PathRenderer::~PathRenderer() = default;

void PathRenderer::initialize(
    QRhi& rhi, QRhiRenderPassDescriptor& descriptor, int sample_count) {
  release();
  m_rhi = &rhi;
  m_corners.reset(rhi.newBuffer(QRhiBuffer::Immutable,
    QRhiBuffer::VertexBuffer, sizeof(CORNERS)));
  create(*m_corners);
  m_uniform_stride = static_cast<std::uint32_t>(
    rhi.ubufAligned(UNIFORMS_SIZE));
  reserve_uniforms(MINIMUM_UNIFORM_COUNT);
  m_atlas.reset(rhi.newTexture(QRhiTexture::RGBA8,
    QSize(STRIP_ATLAS_WIDTH, MINIMUM_ATLAS_HEIGHT)));
  create(*m_atlas);
  m_paints.reset(rhi.newTexture(QRhiTexture::RGBA32F,
    QSize(PAINT_TABLE_WIDTH, 1)));
  create(*m_paints);
  m_ramps.reset(rhi.newTexture(QRhiTexture::RGBA8,
    QSize(GRADIENT_RAMP_WIDTH, 1)));
  create(*m_ramps);
  m_blank.reset(rhi.newTexture(QRhiTexture::RGBA8, QSize(1, 1)));
  create(*m_blank);
  m_nearest.reset(rhi.newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest,
    QRhiSampler::None, QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
  create(*m_nearest);
  m_linear.reset(rhi.newSampler(QRhiSampler::Linear, QRhiSampler::Linear,
    QRhiSampler::Linear, QRhiSampler::ClampToEdge,
    QRhiSampler::ClampToEdge));
  create(*m_linear);
  m_format_texture.reset(rhi.newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1,
    QRhiTexture::RenderTarget));
  create(*m_format_texture);
  m_format_target.reset(rhi.newTextureRenderTarget(
    QRhiTextureRenderTargetDescription(
      QRhiColorAttachment(m_format_texture.get()))));
  m_format_descriptor.reset(
    m_format_target->newCompatibleRenderPassDescriptor());
  m_format_target->setRenderPassDescriptor(m_format_descriptor.get());
  create(*m_format_target);
  m_layout_uniforms.reset(rhi.newBuffer(QRhiBuffer::Dynamic,
    QRhiBuffer::UniformBuffer, m_uniform_stride));
  create(*m_layout_uniforms);
  m_layout.reset(rhi.newShaderResourceBindings());
  m_layout->setBindings({
    QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0,
      QRhiShaderResourceBinding::VertexStage |
        QRhiShaderResourceBinding::FragmentStage, m_layout_uniforms.get(),
      UNIFORMS_SIZE),
    QRhiShaderResourceBinding::sampledTexture(1,
      QRhiShaderResourceBinding::FragmentStage, m_atlas.get(),
      m_nearest.get()),
    QRhiShaderResourceBinding::sampledTexture(2,
      QRhiShaderResourceBinding::VertexStage |
        QRhiShaderResourceBinding::FragmentStage, m_paints.get(),
      m_nearest.get()),
    QRhiShaderResourceBinding::sampledTexture(3,
      QRhiShaderResourceBinding::FragmentStage, m_ramps.get(),
      m_linear.get()),
    QRhiShaderResourceBinding::sampledTexture(4,
      QRhiShaderResourceBinding::FragmentStage, m_blank.get(),
      m_linear.get()),
    QRhiShaderResourceBinding::sampledTexture(5,
      QRhiShaderResourceBinding::FragmentStage, m_blank.get(),
      m_linear.get())});
  create(*m_layout);
  m_pipeline = make_pipeline(
    rhi, PlanPipeline::OVER, *m_layout, descriptor, sample_count);
  m_solid_pipeline = make_pipeline(
    rhi, PlanPipeline::SOLID, *m_layout, descriptor, sample_count);
  m_solid = make_pipeline(
    rhi, PlanPipeline::SOLID, *m_layout, *m_format_descriptor, 1);
  m_over = make_pipeline(
    rhi, PlanPipeline::OVER, *m_layout, *m_format_descriptor, 1);
  m_scissored_solid = make_pipeline(
    rhi, PlanPipeline::SOLID, *m_layout, *m_format_descriptor, 1, true);
  m_scissored_over = make_pipeline(
    rhi, PlanPipeline::OVER, *m_layout, *m_format_descriptor, 1, true);
  m_blend = make_pipeline(
    rhi, PlanPipeline::BLEND, *m_layout, *m_format_descriptor, 1);
  m_blur = make_pipeline(
    rhi, PlanPipeline::BLUR, *m_layout, *m_format_descriptor, 1);
}

void PathRenderer::release() {
  m_bindings.clear();
  m_blur.reset();
  m_blend.reset();
  m_scissored_over.reset();
  m_scissored_solid.reset();
  m_over.reset();
  m_solid.reset();
  m_solid_pipeline.reset();
  m_pipeline.reset();
  m_layout.reset();
  m_layout_uniforms.reset();
  m_surfaces.clear();
  m_image_textures.clear();
  m_images = std::make_shared<ImageStore>();
  m_format_target.reset();
  m_format_descriptor.reset();
  m_format_texture.reset();
  m_linear.reset();
  m_nearest.reset();
  m_blank.reset();
  m_ramps.reset();
  m_paints.reset();
  m_atlas.reset();
  m_uniforms.reset();
  m_strips.reset();
  m_corners.reset();
  m_is_corners_uploaded = false;
  m_rhi = nullptr;
}

void PathRenderer::share_images(const PathRenderer& renderer) {
  m_images = renderer.m_images;
}

void PathRenderer::prepare(QRhiResourceUpdateBatch& batch,
    const DrawList& list, const Matrix& view, QSize size) {
  prepare(batch, to_sequence(list), view, size);
}

void PathRenderer::prepare(QRhiResourceUpdateBatch& batch,
    const DrawSequence& commands, const Matrix& view, QSize size) {
  m_rasterizer.rasterize(commands, view, size, m_scene);
  auto options = PlanOptions(
    m_rhi->clipSpaceCorrMatrix(), m_rhi->isYUpInFramebuffer());
  make_render_plan(commands, m_scene, view, size, options, m_plan);
  m_size = size;
  upload(batch);
}

void PathRenderer::prepare(QRhiResourceUpdateBatch& batch,
    const DrawSequence& commands, const Matrix& view, QSize size,
    const QRect& region) {
  m_rasterizer.rasterize(commands, view, size, region, m_scene);
  auto options = PlanOptions(
    m_rhi->clipSpaceCorrMatrix(), m_rhi->isYUpInFramebuffer());
  make_render_plan(commands, m_scene, view, size, region, options, m_plan);
  m_size = size;
  upload(batch);
}

void PathRenderer::upload(QRhiResourceUpdateBatch& batch) {
  if(!m_is_corners_uploaded) {
    batch.uploadStaticBuffer(m_corners.get(), CORNERS.data());
    m_is_corners_uploaded = true;
  }
  auto atlas_height = std::max(MINIMUM_ATLAS_HEIGHT,
    static_cast<int>(std::bit_ceil(
      static_cast<unsigned int>(m_scene.get_atlas_height()))));
  auto limit = m_rhi->resourceLimit(QRhi::TextureSizeMax);
  if(atlas_height > limit) {
    if(m_scene.get_atlas_height() > limit) {
      throw std::runtime_error("The coverage atlas is too large.");
    }
    atlas_height = limit;
  }
  reserve_texture(
    m_atlas, QRhiTexture::RGBA8, QSize(STRIP_ATLAS_WIDTH, atlas_height));
  auto paint_rows = std::max<std::size_t>(1,
    (m_plan.m_paints.size() + PAINT_TABLE_WIDTH - 1) / PAINT_TABLE_WIDTH);
  reserve_texture(m_paints, QRhiTexture::RGBA32F, QSize(PAINT_TABLE_WIDTH,
    static_cast<int>(std::bit_ceil(paint_rows))));
  reserve_texture(m_ramps, QRhiTexture::RGBA8, QSize(GRADIENT_RAMP_WIDTH,
    static_cast<int>(std::bit_ceil(static_cast<unsigned int>(
      std::max(1, m_plan.get_ramp_height()))))));
  if(auto height = m_scene.get_atlas_height()) {
    auto description = QRhiTextureSubresourceUploadDescription(
      QByteArray::fromRawData(
        reinterpret_cast<const char*>(m_scene.m_atlas.data()),
        static_cast<qsizetype>(
          m_scene.m_atlas.size() * sizeof(std::uint32_t))));
    description.setSourceSize(QSize(STRIP_ATLAS_WIDTH, height));
    batch.uploadTexture(m_atlas.get(), QRhiTextureUploadDescription(
      QRhiTextureUploadEntry(0, 0, description)));
  }
  if(!m_plan.m_paints.empty()) {
    m_plan.m_paints.resize(
      paint_rows * PAINT_TABLE_WIDTH, std::array<float, 4>({0, 0, 0, 0}));
    auto description = QRhiTextureSubresourceUploadDescription(
      QByteArray::fromRawData(
        reinterpret_cast<const char*>(m_plan.m_paints.data()),
        static_cast<qsizetype>(
          m_plan.m_paints.size() * sizeof(std::array<float, 4>))));
    description.setSourceSize(
      QSize(PAINT_TABLE_WIDTH, static_cast<int>(paint_rows)));
    batch.uploadTexture(m_paints.get(), QRhiTextureUploadDescription(
      QRhiTextureUploadEntry(0, 0, description)));
  }
  if(auto height = m_plan.get_ramp_height()) {
    auto description = QRhiTextureSubresourceUploadDescription(
      QByteArray::fromRawData(
        reinterpret_cast<const char*>(m_plan.m_ramps.data()),
        static_cast<qsizetype>(
          m_plan.m_ramps.size() * sizeof(std::uint32_t))));
    description.setSourceSize(QSize(GRADIENT_RAMP_WIDTH, height));
    batch.uploadTexture(m_ramps.get(), QRhiTextureUploadDescription(
      QRhiTextureUploadEntry(0, 0, description)));
  }
  auto strip_count = m_scene.m_strips.size() + m_plan.m_strips.size();
  if(strip_count != 0) {
    reserve_strips(strip_count * sizeof(Strip));
    if(!m_scene.m_strips.empty()) {
      batch.uploadStaticBuffer(m_strips.get(), 0,
        static_cast<quint32>(m_scene.m_strips.size() * sizeof(Strip)),
        m_scene.m_strips.data());
    }
    if(!m_plan.m_strips.empty()) {
      batch.uploadStaticBuffer(m_strips.get(),
        static_cast<quint32>(m_scene.m_strips.size() * sizeof(Strip)),
        static_cast<quint32>(m_plan.m_strips.size() * sizeof(Strip)),
        m_plan.m_strips.data());
    }
  }
  reserve_uniforms(m_plan.m_uniforms.size());
  auto sizes = std::array<float, 4>({
    static_cast<float>(m_atlas->pixelSize().width()),
    static_cast<float>(m_atlas->pixelSize().height()),
    static_cast<float>(m_paints->pixelSize().width()),
    static_cast<float>(m_paints->pixelSize().height())});
  for(auto i = std::size_t(0); i != m_plan.m_uniforms.size(); ++i) {
    auto& uniforms = m_plan.m_uniforms[i];
    std::copy(sizes.begin(), sizes.end(), uniforms.begin() + 16);
    uniforms[31] = static_cast<float>(m_ramps->pixelSize().height());
    batch.updateDynamicBuffer(m_uniforms.get(),
      static_cast<quint32>(i * m_uniform_stride), UNIFORMS_SIZE,
      uniforms.data());
  }
  prepare_surfaces();
  prepare_images(batch);
}

void PathRenderer::render(QRhiCommandBuffer& buffer,
    QRhiRenderTarget& target, const QColor& background,
    QRhiResourceUpdateBatch* batch) {
  record_steps(buffer, &target, background, batch);
}

void PathRenderer::render(QRhiCommandBuffer& buffer,
    const QColor& background, QRhiResourceUpdateBatch* batch) {
  record_steps(buffer, nullptr, background, batch);
}

QRhiTexture& PathRenderer::get_region_texture() const {
  return *m_surfaces[m_assignments[m_plan.m_target]].m_texture;
}

void PathRenderer::record_steps(QRhiCommandBuffer& buffer,
    QRhiRenderTarget* target, const QColor& background,
    QRhiResourceUpdateBatch* batch) {
  for(auto& step : m_plan.m_steps) {
    if(auto copy = std::get_if<PlanCopy>(&step)) {
      if(!batch) {
        batch = m_rhi->nextResourceUpdateBatch();
      }
      auto description = QRhiTextureCopyDescription();
      description.setPixelSize(copy->m_region.size());
      description.setSourceTopLeft(copy->m_region.topLeft());
      description.setDestinationTopLeft(copy->m_position);
      batch->copyTexture(
        m_surfaces[m_assignments[copy->m_destination]].m_texture.get(),
        m_surfaces[m_assignments[copy->m_source]].m_texture.get(),
        description);
      buffer.resourceUpdate(batch);
      batch = nullptr;
      continue;
    }
    auto& pass = std::get<PlanPass>(step);
    auto clear = QColor(0, 0, 0, 0);
    if(pass.m_clear == PlanClear::BACKGROUND) {
      clear = background;
    }
    if(pass.m_target < 0) {
      buffer.beginPass(target, clear, QRhiDepthStencilClearValue(1, 0),
        batch);
    } else {
      auto& surface = m_surfaces[m_assignments[pass.m_target]];
      auto render_target = surface.m_clearing.get();
      if(pass.m_clear == PlanClear::KEEP) {
        render_target = surface.m_keeping.get();
      }
      buffer.beginPass(render_target, clear, QRhiDepthStencilClearValue(1, 0),
        batch);
    }
    batch = nullptr;
    record(buffer, pass, pass.m_target < 0);
    buffer.endPass();
  }
  if(batch) {
    buffer.resourceUpdate(batch);
  }
}

const StripScene& PathRenderer::get_scene() const {
  return m_scene;
}

const RenderPlan& PathRenderer::get_plan() const {
  return m_plan;
}

void PathRenderer::reserve_strips(std::size_t size) {
  if(m_strips && m_strips->size() >= size) {
    return;
  }
  auto capacity = std::max(MINIMUM_STRIPS_SIZE, std::bit_ceil(size));
  m_strips.reset(m_rhi->newBuffer(QRhiBuffer::Static,
    QRhiBuffer::VertexBuffer, static_cast<quint32>(capacity)));
  create(*m_strips);
}

void PathRenderer::reserve_uniforms(std::size_t count) {
  auto size = std::max<std::size_t>(count, 1) * m_uniform_stride;
  if(m_uniforms && m_uniforms->size() >= size) {
    return;
  }
  auto capacity = std::bit_ceil(std::max(size,
    static_cast<std::size_t>(MINIMUM_UNIFORM_COUNT * m_uniform_stride)));
  auto uniforms = std::unique_ptr<QRhiBuffer>(m_rhi->newBuffer(
    QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
    static_cast<quint32>(capacity)));
  create(*uniforms);
  m_bindings.clear();
  m_uniforms = std::move(uniforms);
}

void PathRenderer::reserve_texture(std::unique_ptr<QRhiTexture>& texture,
    QRhiTexture::Format format, QSize size) {
  if(texture->pixelSize().width() >= size.width() &&
      texture->pixelSize().height() >= size.height()) {
    return;
  }
  texture.reset(m_rhi->newTexture(format, size));
  create(*texture);
  m_bindings.clear();
}

void PathRenderer::prepare_surfaces() {
  for(auto& surface : m_surfaces) {
    surface.m_is_used = false;
  }
  m_assignments.assign(m_plan.m_textures.size(), -1);
  for(auto i = std::size_t(0); i != m_plan.m_textures.size(); ++i) {
    auto size = m_plan.m_textures[i];
    auto match = std::find_if(m_surfaces.begin(), m_surfaces.end(),
      [&] (const auto& surface) {
        return !surface.m_is_used && surface.m_size == size;
      });
    if(match == m_surfaces.end()) {
      auto surface = Surface();
      surface.m_size = size;
      surface.m_texture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, size, 1,
        QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
      create(*surface.m_texture);
      surface.m_clearing.reset(m_rhi->newTextureRenderTarget(
        QRhiTextureRenderTargetDescription(
          QRhiColorAttachment(surface.m_texture.get()))));
      surface.m_clearing_descriptor.reset(
        surface.m_clearing->newCompatibleRenderPassDescriptor());
      surface.m_clearing->setRenderPassDescriptor(
        surface.m_clearing_descriptor.get());
      create(*surface.m_clearing);
      surface.m_keeping.reset(m_rhi->newTextureRenderTarget(
        QRhiTextureRenderTargetDescription(
          QRhiColorAttachment(surface.m_texture.get())),
        QRhiTextureRenderTarget::PreserveColorContents));
      surface.m_keeping_descriptor.reset(
        surface.m_keeping->newCompatibleRenderPassDescriptor());
      surface.m_keeping->setRenderPassDescriptor(
        surface.m_keeping_descriptor.get());
      create(*surface.m_keeping);
      m_surfaces.push_back(std::move(surface));
      match = m_surfaces.end() - 1;
    }
    match->m_is_used = true;
    match->m_preparation = m_preparations;
    m_assignments[i] = static_cast<int>(match - m_surfaces.begin());
  }
  ++m_preparations;
  auto spares = std::vector<std::size_t>();
  auto spare_area = 0LL;
  for(auto i = std::size_t(0); i != m_surfaces.size(); ++i) {
    if(!m_surfaces[i].m_is_used) {
      spares.push_back(i);
      spare_area += static_cast<long long>(m_surfaces[i].m_size.width()) *
        m_surfaces[i].m_size.height();
    }
  }
  if(spare_area <= MAXIMUM_SPARE_AREA) {
    return;
  }
  std::sort(spares.begin(), spares.end(), [&] (auto left, auto right) {
    return m_surfaces[left].m_preparation < m_surfaces[right].m_preparation;
  });
  auto is_released = std::vector<bool>(m_surfaces.size(), false);
  for(auto spare : spares) {
    if(spare_area <= MAXIMUM_SPARE_AREA) {
      break;
    }
    auto& surface = m_surfaces[spare];
    spare_area -= static_cast<long long>(surface.m_size.width()) *
      surface.m_size.height();
    is_released[spare] = true;
    auto texture = surface.m_texture.get();
    std::erase_if(m_bindings, [&] (const auto& binding) {
      return std::get<0>(binding.first) == texture ||
        std::get<1>(binding.first) == texture;
    });
  }
  auto kept = std::vector<Surface>();
  auto indices = std::vector<int>(m_surfaces.size(), -1);
  for(auto i = std::size_t(0); i != m_surfaces.size(); ++i) {
    if(!is_released[i]) {
      indices[i] = static_cast<int>(kept.size());
      kept.push_back(std::move(m_surfaces[i]));
    }
  }
  m_surfaces = std::move(kept);
  for(auto& assignment : m_assignments) {
    assignment = indices[assignment];
  }
}

void PathRenderer::prepare_images(QRhiResourceUpdateBatch& batch) {
  auto& store = *m_images;
  ++store.m_uses;
  auto limit = m_rhi->resourceLimit(QRhi::TextureSizeMax);
  auto textures = std::vector<std::shared_ptr<QRhiTexture>>();
  textures.reserve(m_plan.m_images.size());
  for(auto& image : m_plan.m_images) {
    auto& entry = store.m_entries[image.get()];
    if(!entry.m_texture || entry.m_image.lock() != image) {
      auto upload = to_upload(*image, limit);
      entry.m_image = image;
      entry.m_texture = std::shared_ptr<QRhiTexture>(m_rhi->newTexture(
        QRhiTexture::RGBA8, upload.size(), 1, QRhiTexture::MipMapped));
      create(*entry.m_texture);
      batch.uploadTexture(entry.m_texture.get(), make_mipmaps(upload));
    }
    entry.m_use = store.m_uses;
    textures.push_back(entry.m_texture);
  }
  auto kept = std::unordered_set<const QRhiTexture*>();
  for(auto& texture : textures) {
    kept.insert(texture.get());
  }
  auto is_released = std::any_of(m_image_textures.begin(),
    m_image_textures.end(), [&] (const auto& texture) {
      return !kept.contains(texture.get());
    });
  m_image_textures = std::move(textures);
  if(is_released) {
    m_bindings.clear();
  }
  auto spares = std::vector<std::pair<std::uint64_t, const QImage*>>();
  auto spare_area = 0LL;
  for(auto entry = store.m_entries.begin(); entry != store.m_entries.end();) {
    if(entry->second.m_image.expired()) {
      entry = store.m_entries.erase(entry);
      continue;
    }
    if(entry->second.m_texture.use_count() == 1) {
      auto size = entry->second.m_texture->pixelSize();
      spare_area += static_cast<long long>(size.width()) * size.height();
      spares.emplace_back(entry->second.m_use, entry->first);
    }
    ++entry;
  }
  std::sort(spares.begin(), spares.end());
  for(auto& spare : spares) {
    if(spare_area <= MAXIMUM_SPARE_IMAGE_AREA) {
      break;
    }
    auto entry = store.m_entries.find(spare.second);
    auto size = entry->second.m_texture->pixelSize();
    spare_area -= static_cast<long long>(size.width()) * size.height();
    store.m_entries.erase(entry);
  }
}

QRhiTexture* PathRenderer::get_texture(const PlanSource& source) {
  if(source.m_texture >= 0) {
    return m_surfaces[m_assignments[source.m_texture]].m_texture.get();
  } else if(source.m_image >= 0 &&
      static_cast<std::size_t>(source.m_image) < m_image_textures.size()) {
    return m_image_textures[source.m_image].get();
  }
  return m_blank.get();
}

QRhiShaderResourceBindings& PathRenderer::get_bindings(
    QRhiTexture* source, QRhiTexture* backdrop, PlanPipeline pipeline) {
  auto& bindings = m_bindings[std::tuple(source, backdrop, pipeline)];
  if(bindings) {
    return *bindings;
  }
  bindings.reset(m_rhi->newShaderResourceBindings());
  bindings->setBindings({
    QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0,
      QRhiShaderResourceBinding::VertexStage |
        QRhiShaderResourceBinding::FragmentStage, m_uniforms.get(),
      UNIFORMS_SIZE),
    QRhiShaderResourceBinding::sampledTexture(1,
      QRhiShaderResourceBinding::FragmentStage, m_atlas.get(),
      m_nearest.get()),
    QRhiShaderResourceBinding::sampledTexture(2,
      QRhiShaderResourceBinding::VertexStage |
        QRhiShaderResourceBinding::FragmentStage, m_paints.get(),
      m_nearest.get()),
    QRhiShaderResourceBinding::sampledTexture(3,
      QRhiShaderResourceBinding::FragmentStage, m_ramps.get(),
      m_linear.get()),
    QRhiShaderResourceBinding::sampledTexture(4,
      QRhiShaderResourceBinding::FragmentStage, source, m_linear.get()),
    QRhiShaderResourceBinding::sampledTexture(5,
      QRhiShaderResourceBinding::FragmentStage, backdrop, m_linear.get())});
  create(*bindings);
  return *bindings;
}

QRhiGraphicsPipeline& PathRenderer::get_pipeline(
    PlanPipeline pipeline, bool is_external, bool is_scissored) {
  if(is_scissored) {
    if(pipeline == PlanPipeline::SOLID) {
      return *m_scissored_solid;
    }
    return *m_scissored_over;
  } else if(is_external) {
    if(pipeline == PlanPipeline::SOLID) {
      return *m_solid_pipeline;
    }
    return *m_pipeline;
  } else if(pipeline == PlanPipeline::SOLID) {
    return *m_solid;
  } else if(pipeline == PlanPipeline::BLEND) {
    return *m_blend;
  } else if(pipeline == PlanPipeline::BLUR) {
    return *m_blur;
  }
  return *m_over;
}

void PathRenderer::record(
    QRhiCommandBuffer& buffer, const PlanPass& pass, bool is_external) {
  auto size = m_size;
  if(!is_external) {
    size = m_surfaces[m_assignments[pass.m_target]].m_size;
  }
  auto current = static_cast<QRhiGraphicsPipeline*>(nullptr);
  for(auto& draw : pass.m_draws) {
    auto is_scissored = !draw.m_scissor.isEmpty();
    auto& pipeline =
      get_pipeline(draw.m_pipeline, is_external, is_scissored);
    if(&pipeline != current) {
      buffer.setGraphicsPipeline(&pipeline);
      buffer.setViewport(QRhiViewport(0, 0,
        static_cast<float>(size.width()), static_cast<float>(size.height())));
      current = &pipeline;
    }
    if(is_scissored) {
      auto& scissor = draw.m_scissor;
      buffer.setScissor(QRhiScissor(scissor.x(),
        size.height() - scissor.y() - scissor.height(), scissor.width(),
        scissor.height()));
    }
    auto uniforms = draw.m_uniforms;
    if(uniforms < 0) {
      uniforms = pass.m_uniforms;
    }
    auto offset = QRhiCommandBuffer::DynamicOffset(
      0, static_cast<quint32>(uniforms * m_uniform_stride));
    auto backdrop = m_blank.get();
    if(draw.m_backdrop >= 0) {
      backdrop = m_surfaces[m_assignments[draw.m_backdrop]].m_texture.get();
    }
    buffer.setShaderResources(
      &get_bindings(get_texture(draw.m_source), backdrop, draw.m_pipeline),
      1, &offset);
    const auto inputs = std::array<QRhiCommandBuffer::VertexInput, 2>({
      QRhiCommandBuffer::VertexInput(m_corners.get(), 0),
      QRhiCommandBuffer::VertexInput(m_strips.get(),
        static_cast<quint32>(draw.m_first * sizeof(Strip)))});
    buffer.setVertexInput(0, static_cast<int>(inputs.size()), inputs.data());
    buffer.draw(4, draw.m_count);
  }
}
