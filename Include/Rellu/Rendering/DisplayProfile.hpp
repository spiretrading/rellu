#ifndef RELLU_RENDERING_DISPLAY_PROFILE_HPP
#define RELLU_RENDERING_DISPLAY_PROFILE_HPP
#include <array>
#include <optional>
#include <vector>
#include <QByteArrayView>
#include <QColor>
#include <QFloat16>
#include <QImage>

namespace Rellu {

  /**
   * Maps the encoded value of a color channel to its linear intensity, as
   * the tone reproduction curve of an ICC profile does, both ranging over
   * [0, 1].
   */
  class ToneCurve {
    public:

      /** Constructs the identity curve. */
      ToneCurve() noexcept;

      /**
       * Constructs a curve raising its input to a power.
       * @param gamma The power.
       */
      explicit ToneCurve(double gamma) noexcept;

      /**
       * Constructs a parametric curve of the ICC's function type 4, mapping
       * x to (a x + b)^g + e from d up and to c x + f below d.
       * @param parameters The parameters g, a, b, c, d, e and f in turn.
       */
      explicit ToneCurve(const std::array<double, 7>& parameters) noexcept;

      /**
       * Constructs a curve interpolating samples linearly.
       * @param samples The intensities of evenly spaced values from 0 to 1,
       *        at least two.
       */
      explicit ToneCurve(std::vector<double> samples);

      /**
       * Returns the linear intensity of an encoded value.
       * @param value The encoded value, clamped to [0, 1].
       */
      double operator ()(double value) const;

      /**
       * Returns the least encoded value whose intensity reaches an intensity.
       * @param intensity The linear intensity.
       */
      double invert(double intensity) const;

      bool operator ==(const ToneCurve&) const = default;

    private:
      std::array<double, 7> m_parameters;
      std::vector<double> m_samples;
  };

  /**
   * Describes the colors of a display as an RGB ICC profile with primaries
   * and tone reproduction curves does.
   */
  struct DisplayProfile {

    /**
     * The XYZ coordinates in the ICC's D50 profile connection space of the
     * red, green and blue primaries at full intensity, indexed by coordinate
     * and then by primary.
     */
    std::array<std::array<double, 3>, 3> m_primaries;

    /** The tone reproduction curves of the red, green and blue channels. */
    std::array<ToneCurve, 3> m_curves;

    bool operator ==(const DisplayProfile&) const = default;
  };

  /** Returns the DisplayProfile of sRGB. */
  const DisplayProfile& get_srgb_profile();

  /**
   * Reads a DisplayProfile from an ICC profile.
   * @param data The contents of the ICC profile.
   * @return The profile, or none if the data is not an RGB profile with an
   *         XYZ connection space, linearly independent primaries and tone
   *         reproduction curves.
   */
  std::optional<DisplayProfile> read_icc_profile(QByteArrayView data);

  /**
   * Converts sRGB colors to the colors of a display by the relative
   * colorimetric intent, clipping colors outside the display's gamut.
   */
  class DisplayConversion {
    public:

      /** The number of entries of the table returned by get_table. */
      static constexpr auto TABLE_SIZE = 1024;

      /**
       * Constructs a DisplayConversion.
       * @param profile The profile of the display, whose primaries are
       *        linearly independent.
       */
      explicit DisplayConversion(DisplayProfile profile);

      /** Returns the profile of the display. */
      const DisplayProfile& get_profile() const;

      /**
       * Returns <code>true</code> iff the conversion leaves sRGB colors as
       * they are once rounded to 8 bits a channel.
       */
      bool is_identity() const;

      /**
       * Returns the matrix, row by row, mapping the linear intensities of an
       * sRGB color to those of the display.
       */
      const std::array<float, 9>& get_matrix() const;

      /**
       * Returns the encoded values of the display's red, green, blue and an
       * alpha of 1 in turn for TABLE_SIZE linear intensities, those whose
       * cube roots are evenly spaced from 0 to 1.
       */
      const std::vector<qfloat16>& get_table() const;

      /**
       * Converts a color.
       * @param color The sRGB color, whose components are taken as
       *        premultiplied by its alpha.
       * @return The display's color, premultiplied by the same alpha.
       */
      QColor convert(const QColor& color) const;

      /**
       * Converts the colors of an image in place, as convert converts each
       * pixel.
       * @param image The sRGB image, converted to the premultiplied ARGB32
       *        format unless it is in that format or the RGB32 format.
       */
      void convert(QImage& image) const;

    private:
      DisplayProfile m_profile;
      std::array<float, 9> m_matrix;
      std::vector<qfloat16> m_table;
      std::array<float, 256> m_intensities;
      bool m_is_identity;

      std::array<float, 3> encode(
        const std::array<float, 3>& intensities) const;
  };
}

#endif
