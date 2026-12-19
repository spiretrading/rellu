#ifndef RELLU_RENDERING_DISPLAY_CONVERTER_HPP
#define RELLU_RENDERING_DISPLAY_CONVERTER_HPP
#include <cstdint>
#include <memory>
#include <QSize>
#include <rhi/qrhi.h>
#include "Rellu/Rendering/DisplayProfile.hpp"

namespace Rellu {

  /**
   * Converts the sRGB colors a texture holds to a display's colors in place,
   * in a render pass of its own.
   */
  class DisplayConverter {
    public:

      /** Constructs a DisplayConverter converting nothing. */
      DisplayConverter();

      ~DisplayConverter();

      /** Returns the conversion applied, or null. */
      const std::shared_ptr<const DisplayConversion>& get_conversion() const;

      /**
       * Sets the conversion applied.
       * @param conversion The conversion, or null to convert nothing.
       */
      void set_conversion(std::shared_ptr<const DisplayConversion> conversion);

      /**
       * Creates the graphics resources used to convert.
       * @param rhi The QRhi that frames are recorded with.
       */
      void initialize(QRhi& rhi);

      /** Releases the graphics resources created by initialize. */
      void release();

      /**
       * Records the conversion of what a render target holds, doing nothing
       * unless a conversion is set and the render target is a texture render
       * target.
       * @param buffer The command buffer, without an active render pass.
       * @param target The render target, whose premultiplied colors are
       *        converted.
       */
      void render(QRhiCommandBuffer& buffer, QRhiRenderTarget& target);

      /**
       * Records the conversion of what a texture holds, doing nothing unless
       * a conversion is set.
       * @param buffer The command buffer, without an active render pass.
       * @param texture The single sampled texture, usable as a render target,
       *        whose premultiplied colors are converted.
       */
      void render(QRhiCommandBuffer& buffer, QRhiTexture& texture);

    private:
      std::shared_ptr<const DisplayConversion> m_conversion;
      bool m_is_current;
      QRhi* m_rhi;
      QRhiTexture* m_texture;
      std::uint64_t m_native;
      QSize m_size;
      QRhiTexture::Format m_format;
      std::unique_ptr<QRhiTexture> m_copy;
      std::unique_ptr<QRhiTextureRenderTarget> m_target;
      std::unique_ptr<QRhiRenderPassDescriptor> m_descriptor;
      std::unique_ptr<QRhiBuffer> m_vertices;
      std::unique_ptr<QRhiBuffer> m_uniforms;
      std::unique_ptr<QRhiTexture> m_table;
      std::unique_ptr<QRhiSampler> m_nearest;
      std::unique_ptr<QRhiSampler> m_linear;
      std::unique_ptr<QRhiShaderResourceBindings> m_layout;
      std::unique_ptr<QRhiShaderResourceBindings> m_bindings;
      std::unique_ptr<QRhiGraphicsPipeline> m_pipeline;
      bool m_is_vertices_uploaded;

      DisplayConverter(const DisplayConverter&) = delete;
      DisplayConverter& operator =(const DisplayConverter&) = delete;
      void prepare_resources();
      void prepare_target(QRhiTexture& texture);
  };
}

#endif
