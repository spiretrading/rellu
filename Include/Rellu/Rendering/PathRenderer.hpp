#ifndef RELLU_RENDERING_PATH_RENDERER_HPP
#define RELLU_RENDERING_PATH_RENDERER_HPP
#include <cstdint>
#include <map>
#include <memory>
#include <tuple>
#include <unordered_map>
#include <vector>
#include <QColor>
#include <QImage>
#include <QSize>
#include <rhi/qrhi.h>
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Rendering/DrawList.hpp"
#include "Rellu/Rendering/RenderPlan.hpp"
#include "Rellu/Rendering/StripRasterizer.hpp"

namespace Rellu {

  /**
   * Draws a DrawList's filled paths with antialiasing based on the exact
   * area each path covers in every pixel, compositing layers and effects
   * through intermediate textures. Each frame first prepares the draw list
   * outside of a render pass, then renders it. A list without layers or
   * backdrop blurs draws in a single pass.
   */
  class PathRenderer {
    public:

      /** Constructs a PathRenderer. */
      PathRenderer();

      ~PathRenderer();

      /**
       * Creates the graphics resources used to draw.
       * @param rhi The QRhi that frames are recorded with.
       * @param descriptor The render pass descriptor compatible with every
       *        render target drawn to.
       * @param sample_count The sample count of every render target drawn to.
       */
      void initialize(QRhi& rhi, QRhiRenderPassDescriptor& descriptor,
        int sample_count);

      /** Releases the graphics resources created by initialize. */
      void release();

      /**
       * Keeps the textures of the images drawn and the memory drawn in
       * together with another PathRenderer initialized with the same QRhi, so
       * that an image drawn by both is uploaded once, with the batch of the
       * first preparation drawing it, which must be submitted before the
       * other draws it. What either prepares must be drawn, and its region
       * texture read, before the other prepares.
       * @param renderer The other PathRenderer.
       */
      void share(const PathRenderer& renderer);

      /**
       * Rasterizes a draw list and records the uploads needed to draw it.
       * @param batch The batch receiving the uploads, which must be submitted
       *        within the frame drawing the list.
       * @param list The draw list to draw, which must remain unchanged until
       *        it is drawn.
       * @param view The transform from document coordinates to pixels of the
       *        render target.
       * @param size The size in pixels of the render target.
       */
      void prepare(QRhiResourceUpdateBatch& batch, const DrawList& list,
        const Matrix& view, QSize size);

      /**
       * Rasterizes a draw sequence and records the uploads needed to draw it.
       * @param batch The batch receiving the uploads, which must be submitted
       *        within the frame drawing the sequence.
       * @param commands The draw sequence to draw, whose commands must remain
       *        unchanged until it is drawn.
       * @param view The transform from document coordinates to pixels of the
       *        render target.
       * @param size The size in pixels of the render target.
       */
      void prepare(QRhiResourceUpdateBatch& batch,
        const DrawSequence& commands, const Matrix& view, QSize size);

      /**
       * Rasterizes what a draw sequence needs to draw a region of pixels into
       * a texture and records the uploads needed to draw it. Each pixel of
       * the region is drawn the same whatever the region, provided that the
       * region contains every pixel that the backdrop blurs and blended
       * layers outside of other layers read when drawing it.
       * @param batch The batch receiving the uploads, which must be submitted
       *        within the frame drawing the sequence.
       * @param commands The draw sequence to draw, whose commands must remain
       *        unchanged until it is drawn.
       * @param view The transform from document coordinates to pixels.
       * @param size The size in pixels of the area drawn, which starts at the
       *        origin and contains the region.
       * @param region The region drawn.
       */
      void prepare(QRhiResourceUpdateBatch& batch,
        const DrawSequence& commands, const Matrix& view, QSize size,
        const QRect& region);

      /**
       * Records the drawing of the most recently prepared draw list or
       * sequence, including every render pass.
       * @param buffer The command buffer, without an active render pass.
       * @param target The render target of the prepared size.
       * @param background The color the render target is cleared to, whose
       *        components are taken as premultiplied by its alpha.
       * @param batch A batch submitted with the first render pass, or null.
       */
      void render(QRhiCommandBuffer& buffer, QRhiRenderTarget& target,
        const QColor& background, QRhiResourceUpdateBatch* batch);

      /**
       * Records the drawing of the most recently prepared region into the
       * region texture, including every render pass.
       * @param buffer The command buffer, without an active render pass.
       * @param background The color the region is cleared to, whose
       *        components are taken as premultiplied by its alpha.
       * @param batch A batch submitted with the first render pass, or null.
       */
      void render(QRhiCommandBuffer& buffer, const QColor& background,
        QRhiResourceUpdateBatch* batch);

      /**
       * Returns the RGBA8 texture that the most recently prepared region is
       * drawn to, whose top left as rendered is the region's top left pixel,
       * valid until the next preparation of this PathRenderer or one
       * sharing with it.
       */
      QRhiTexture& get_region_texture() const;

      /** Returns the scene most recently prepared. */
      const StripScene& get_scene() const;

      /** Returns the plan most recently prepared. */
      const RenderPlan& get_plan() const;

    private:
      struct Surface {
        QSize m_size;
        std::unique_ptr<QRhiTexture> m_texture;
        std::unique_ptr<QRhiTextureRenderTarget> m_clearing;
        std::unique_ptr<QRhiTextureRenderTarget> m_keeping;
        std::unique_ptr<QRhiRenderPassDescriptor> m_clearing_descriptor;
        std::unique_ptr<QRhiRenderPassDescriptor> m_keeping_descriptor;
        std::uint64_t m_preparation;
      };
      struct SurfaceStore {
        std::vector<std::unique_ptr<Surface>> m_entries;
        std::uint64_t m_preparations = 0;
        std::uint64_t m_releases = 0;
      };
      struct ImageTexture {
        std::weak_ptr<const QImage> m_image;
        std::shared_ptr<QRhiTexture> m_texture;
        std::uint64_t m_use;
      };
      struct ImageStore {
        std::unordered_map<const QImage*, ImageTexture> m_entries;
        std::uint64_t m_uses = 0;
      };
      QRhi* m_rhi;
      std::shared_ptr<StripRasterizer> m_rasterizer;
      StripScene m_scene;
      RenderPlan m_plan;
      QSize m_size;
      std::unique_ptr<QRhiBuffer> m_corners;
      std::unique_ptr<QRhiBuffer> m_strips;
      std::unique_ptr<QRhiBuffer> m_uniforms;
      std::unique_ptr<QRhiBuffer> m_layout_uniforms;
      std::unique_ptr<QRhiTexture> m_atlas;
      std::unique_ptr<QRhiTexture> m_paints;
      std::unique_ptr<QRhiTexture> m_ramps;
      std::unique_ptr<QRhiTexture> m_blank;
      std::unique_ptr<QRhiSampler> m_nearest;
      std::unique_ptr<QRhiSampler> m_linear;
      std::unique_ptr<QRhiTexture> m_format_texture;
      std::unique_ptr<QRhiTextureRenderTarget> m_format_target;
      std::unique_ptr<QRhiRenderPassDescriptor> m_format_descriptor;
      std::unique_ptr<QRhiShaderResourceBindings> m_layout;
      std::unique_ptr<QRhiGraphicsPipeline> m_pipeline;
      std::unique_ptr<QRhiGraphicsPipeline> m_solid_pipeline;
      std::unique_ptr<QRhiGraphicsPipeline> m_solid;
      std::unique_ptr<QRhiGraphicsPipeline> m_over;
      std::unique_ptr<QRhiGraphicsPipeline> m_scissored_solid;
      std::unique_ptr<QRhiGraphicsPipeline> m_scissored_over;
      std::unique_ptr<QRhiGraphicsPipeline> m_blend;
      std::unique_ptr<QRhiGraphicsPipeline> m_blur;
      std::map<std::tuple<QRhiTexture*, QRhiTexture*, PlanPipeline>,
        std::unique_ptr<QRhiShaderResourceBindings>> m_bindings;
      std::shared_ptr<SurfaceStore> m_surfaces;
      std::uint64_t m_surface_releases;
      std::vector<Surface*> m_assignments;
      std::shared_ptr<ImageStore> m_images;
      std::vector<std::shared_ptr<QRhiTexture>> m_image_textures;
      std::uint32_t m_uniform_stride;
      bool m_is_corners_uploaded;

      PathRenderer(const PathRenderer&) = delete;
      PathRenderer& operator =(const PathRenderer&) = delete;
      void upload(QRhiResourceUpdateBatch& batch);
      void record_steps(QRhiCommandBuffer& buffer, QRhiRenderTarget* target,
        const QColor& background, QRhiResourceUpdateBatch* batch);
      void reserve_strips(std::size_t size);
      void reserve_uniforms(std::size_t size);
      void reserve_texture(std::unique_ptr<QRhiTexture>& texture,
        QRhiTexture::Format format, QSize size);
      void prepare_surfaces();
      void prepare_images(QRhiResourceUpdateBatch& batch);
      QRhiTexture* get_texture(const PlanSource& source);
      QRhiShaderResourceBindings& get_bindings(
        QRhiTexture* source, QRhiTexture* backdrop, PlanPipeline pipeline);
      QRhiGraphicsPipeline& get_pipeline(
        PlanPipeline pipeline, bool is_external, bool is_scissored);
      void record(QRhiCommandBuffer& buffer, const PlanPass& pass,
        bool is_external);
  };
}

#endif
