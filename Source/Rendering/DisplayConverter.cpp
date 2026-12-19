#include <array>
#include <stdexcept>
#include <utility>
#include "Rellu/Rendering/DisplayConverter.hpp"
#include "Rellu/Rendering/Shaders.hpp"

using namespace Rellu;

namespace {
  const auto TRIANGLE = std::array<float, 6>({-1, -1, 3, -1, -1, 3});
  constexpr auto UNIFORMS_SIZE = 16 * sizeof(float);

  void create(auto& resource) {
    if(!resource.create()) {
      throw std::runtime_error("Unable to create a graphics resource.");
    }
  }
}

DisplayConverter::DisplayConverter()
  : m_is_current(false),
    m_rhi(nullptr),
    m_texture(nullptr),
    m_native(0),
    m_format(QRhiTexture::UnknownFormat),
    m_is_vertices_uploaded(false) {}

DisplayConverter::~DisplayConverter() {
  release();
}

const std::shared_ptr<const DisplayConversion>&
    DisplayConverter::get_conversion() const {
  return m_conversion;
}

void DisplayConverter::set_conversion(
    std::shared_ptr<const DisplayConversion> conversion) {
  m_conversion = std::move(conversion);
  m_is_current = false;
}

void DisplayConverter::initialize(QRhi& rhi) {
  release();
  m_rhi = &rhi;
}

void DisplayConverter::release() {
  m_pipeline.reset();
  m_bindings.reset();
  m_layout.reset();
  m_target.reset();
  m_descriptor.reset();
  m_copy.reset();
  m_linear.reset();
  m_nearest.reset();
  m_table.reset();
  m_uniforms.reset();
  m_vertices.reset();
  m_texture = nullptr;
  m_native = 0;
  m_size = QSize();
  m_format = QRhiTexture::UnknownFormat;
  m_is_current = false;
  m_is_vertices_uploaded = false;
  m_rhi = nullptr;
}

void DisplayConverter::render(
    QRhiCommandBuffer& buffer, QRhiRenderTarget& target) {
  if(!m_conversion || !m_rhi ||
      target.resourceType() != QRhiResource::TextureRenderTarget) {
    return;
  }
  auto description =
    static_cast<QRhiTextureRenderTarget&>(target).description();
  if(description.colorAttachmentCount() == 0) {
    return;
  }
  auto attachment = *description.cbeginColorAttachments();
  auto texture = attachment.texture();
  if(!texture || texture->sampleCount() > 1) {
    texture = attachment.resolveTexture();
  }
  if(!texture || texture->sampleCount() > 1) {
    return;
  }
  render(buffer, *texture);
}

void DisplayConverter::render(QRhiCommandBuffer& buffer, QRhiTexture& texture) {
  if(!m_conversion || !m_rhi) {
    return;
  }
  prepare_resources();
  prepare_target(texture);
  auto batch = m_rhi->nextResourceUpdateBatch();
  if(!m_is_vertices_uploaded) {
    batch->uploadStaticBuffer(m_vertices.get(), TRIANGLE.data());
    m_is_vertices_uploaded = true;
  }
  if(!m_is_current) {
    auto& table = m_conversion->get_table();
    auto upload = QRhiTextureSubresourceUploadDescription(table.data(),
      static_cast<quint32>(table.size() * sizeof(qfloat16)));
    batch->uploadTexture(m_table.get(),
      QRhiTextureUploadDescription(QRhiTextureUploadEntry(0, 0, upload)));
    m_is_current = true;
  }
  auto uniforms = std::array<float, 16>();
  auto& matrix = m_conversion->get_matrix();
  for(auto row = 0; row != 3; ++row) {
    for(auto column = 0; column != 3; ++column) {
      uniforms[4 * row + column] = matrix[3 * row + column];
    }
  }
  uniforms[12] = static_cast<float>(m_size.width());
  uniforms[13] = static_cast<float>(m_size.height());
  batch->updateDynamicBuffer(
    m_uniforms.get(), 0, UNIFORMS_SIZE, uniforms.data());
  auto copy = QRhiTextureCopyDescription();
  copy.setPixelSize(m_size);
  batch->copyTexture(m_copy.get(), &texture, copy);
  buffer.beginPass(m_target.get(), QColor(0, 0, 0, 0),
    QRhiDepthStencilClearValue(1, 0), batch);
  buffer.setGraphicsPipeline(m_pipeline.get());
  buffer.setViewport(QRhiViewport(0, 0, static_cast<float>(m_size.width()),
    static_cast<float>(m_size.height())));
  buffer.setShaderResources(m_bindings.get());
  auto input = QRhiCommandBuffer::VertexInput(m_vertices.get(), 0);
  buffer.setVertexInput(0, 1, &input);
  buffer.draw(3);
  buffer.endPass();
}

void DisplayConverter::prepare_resources() {
  if(m_layout) {
    return;
  }
  m_vertices.reset(m_rhi->newBuffer(QRhiBuffer::Immutable,
    QRhiBuffer::VertexBuffer, sizeof(TRIANGLE)));
  create(*m_vertices);
  m_uniforms.reset(m_rhi->newBuffer(
    QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, UNIFORMS_SIZE));
  create(*m_uniforms);
  m_table.reset(m_rhi->newTexture(
    QRhiTexture::RGBA16F, QSize(DisplayConversion::TABLE_SIZE, 1)));
  create(*m_table);
  m_nearest.reset(m_rhi->newSampler(QRhiSampler::Nearest,
    QRhiSampler::Nearest, QRhiSampler::None, QRhiSampler::ClampToEdge,
    QRhiSampler::ClampToEdge));
  create(*m_nearest);
  m_linear.reset(m_rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear,
    QRhiSampler::None, QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
  create(*m_linear);
  m_layout.reset(m_rhi->newShaderResourceBindings());
  m_layout->setBindings({
    QRhiShaderResourceBinding::uniformBuffer(0,
      QRhiShaderResourceBinding::FragmentStage, m_uniforms.get()),
    QRhiShaderResourceBinding::sampledTexture(1,
      QRhiShaderResourceBinding::FragmentStage, m_table.get(),
      m_nearest.get()),
    QRhiShaderResourceBinding::sampledTexture(2,
      QRhiShaderResourceBinding::FragmentStage, m_table.get(),
      m_linear.get())});
  create(*m_layout);
  m_is_current = false;
  m_is_vertices_uploaded = false;
}

void DisplayConverter::prepare_target(QRhiTexture& texture) {
  auto native = texture.nativeTexture().object;
  if(m_target && &texture == m_texture && native == m_native &&
      texture.pixelSize() == m_size) {
    return;
  }
  m_bindings.reset();
  m_target.reset();
  m_copy.reset(m_rhi->newTexture(texture.format(), texture.pixelSize()));
  create(*m_copy);
  auto target = std::unique_ptr<QRhiTextureRenderTarget>(
    m_rhi->newTextureRenderTarget(
      QRhiTextureRenderTargetDescription(QRhiColorAttachment(&texture))));
  auto descriptor = std::unique_ptr<QRhiRenderPassDescriptor>(
    target->newCompatibleRenderPassDescriptor());
  auto is_compatible = m_descriptor && texture.format() == m_format &&
    m_descriptor->isCompatible(descriptor.get());
  if(is_compatible) {
    target->setRenderPassDescriptor(m_descriptor.get());
  } else {
    target->setRenderPassDescriptor(descriptor.get());
  }
  create(*target);
  m_target = std::move(target);
  if(!is_compatible) {
    m_descriptor = std::move(descriptor);
    m_format = texture.format();
    m_pipeline.reset(m_rhi->newGraphicsPipeline());
    m_pipeline->setShaderStages({
      QRhiShaderStage(QRhiShaderStage::Vertex, load_shader("convert.vert")),
      QRhiShaderStage(
        QRhiShaderStage::Fragment, load_shader("convert.frag"))});
    auto layout = QRhiVertexInputLayout();
    layout.setBindings({QRhiVertexInputBinding(2 * sizeof(float))});
    layout.setAttributes({
      QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float2, 0)});
    m_pipeline->setVertexInputLayout(layout);
    m_pipeline->setShaderResourceBindings(m_layout.get());
    m_pipeline->setRenderPassDescriptor(m_descriptor.get());
    create(*m_pipeline);
  }
  m_bindings.reset(m_rhi->newShaderResourceBindings());
  m_bindings->setBindings({
    QRhiShaderResourceBinding::uniformBuffer(0,
      QRhiShaderResourceBinding::FragmentStage, m_uniforms.get()),
    QRhiShaderResourceBinding::sampledTexture(1,
      QRhiShaderResourceBinding::FragmentStage, m_copy.get(),
      m_nearest.get()),
    QRhiShaderResourceBinding::sampledTexture(2,
      QRhiShaderResourceBinding::FragmentStage, m_table.get(),
      m_linear.get())});
  create(*m_bindings);
  m_texture = &texture;
  m_native = native;
  m_size = texture.pixelSize();
}
