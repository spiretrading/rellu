#include <doctest/doctest.h>
#include "Rellu/Rendering/Shaders.hpp"

using namespace Rellu;

TEST_SUITE("Shaders") {
  TEST_CASE("direct3d_bytecode") {
    for(auto name : {"blend.frag", "blit.frag", "blit.vert", "blur.frag",
        "overlay.frag", "overlay.vert", "solid.frag", "solid.vert",
        "strip.frag", "strip.vert"}) {
      auto shader = load_shader(name);
#ifdef Q_OS_WIN
      REQUIRE(!shader.shader(QShaderKey(QShader::DxbcShader,
        QShaderVersion(50))).shader().isEmpty());
#else
      REQUIRE(!shader.shader(QShaderKey(QShader::HlslShader,
        QShaderVersion(50))).shader().isEmpty());
#endif
    }
  }
}
