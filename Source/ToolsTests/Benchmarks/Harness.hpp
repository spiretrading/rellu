#ifndef RELLU_TOOLS_TESTS_HARNESS_HPP
#define RELLU_TOOLS_TESTS_HARNESS_HPP
#include <algorithm>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <vector>
#include <QRect>
#include <QSize>
#include <rhi/qrhi_platform.h>
#include "Rellu/Rendering/Renderer.hpp"

namespace Rellu {

  inline const auto BENCHMARK_SIZE = QSize(1920, 1080);

  using BenchmarkClock = std::chrono::steady_clock;

  inline double to_milliseconds(BenchmarkClock::duration duration) {
    return std::chrono::duration<double, std::milli>(duration).count();
  }

  struct Statistics {
    double m_median;
    double m_maximum;
  };

  inline Statistics get_statistics(std::vector<double> values) {
    if(values.empty()) {
      return Statistics(0, 0);
    }
    std::sort(values.begin(), values.end());
    return Statistics(values[values.size() / 2], values.back());
  }

  class Harness {
    public:
      explicit Harness(Renderer& renderer)
          : m_renderer(&renderer) {
        auto parameters = QRhiD3D11InitParams();
        m_rhi.reset(QRhi::create(QRhi::D3D11, &parameters));
        if(!m_rhi) {
          throw std::runtime_error("Unable to create the QRhi.");
        }
        m_texture.reset(m_rhi->newTexture(
          QRhiTexture::RGBA8, BENCHMARK_SIZE, 1, QRhiTexture::RenderTarget));
        m_texture->create();
        m_depth_stencil.reset(m_rhi->newRenderBuffer(
          QRhiRenderBuffer::DepthStencil, BENCHMARK_SIZE, 1));
        m_depth_stencil->create();
        m_target.reset(m_rhi->newTextureRenderTarget(
          QRhiTextureRenderTargetDescription(
            QRhiColorAttachment(m_texture.get()), m_depth_stencil.get())));
        m_descriptor.reset(m_target->newCompatibleRenderPassDescriptor());
        m_target->setRenderPassDescriptor(m_descriptor.get());
        m_target->create();
        m_renderer->initialize(*m_rhi, *m_descriptor, 1);
      }

      ~Harness() {
        m_renderer->release();
      }

      double render() {
        auto start = BenchmarkClock::now();
        auto buffer = static_cast<QRhiCommandBuffer*>(nullptr);
        m_rhi->beginOffscreenFrame(&buffer);
        m_renderer->render(*buffer, *m_target, 1);
        auto readback = QRhiReadbackDescription(m_texture.get());
        readback.setRect(QRect(0, 0, 1, 1));
        auto batch = m_rhi->nextResourceUpdateBatch();
        batch->readBackTexture(readback, &m_readback);
        buffer->resourceUpdate(batch);
        m_rhi->endOffscreenFrame();
        return to_milliseconds(BenchmarkClock::now() - start);
      }

    private:
      Renderer* m_renderer;
      std::unique_ptr<QRhi> m_rhi;
      std::unique_ptr<QRhiTexture> m_texture;
      std::unique_ptr<QRhiRenderBuffer> m_depth_stencil;
      std::unique_ptr<QRhiRenderPassDescriptor> m_descriptor;
      std::unique_ptr<QRhiTextureRenderTarget> m_target;
      QRhiReadbackResult m_readback;
  };
}

#endif
