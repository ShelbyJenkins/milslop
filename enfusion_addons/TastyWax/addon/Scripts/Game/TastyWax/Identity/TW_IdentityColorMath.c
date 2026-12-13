// Oklab conversion of final eight-bit sRGB, independent of smoke quantization.
// Bjorn Ottosson's transforms: https://bottosson.github.io/posts/oklab/
class TW_IdentityColorMath
{
	//! All colors are linear RGB. Return the candidate with the higher contrast ratio.
	static vector ContrastingColor(vector background, vector first, vector second)
	{
		vector weights = "0.2126 0.7152 0.0722";
		float luminance = vector.Dot(background, weights);
		float firstRatio = ContrastRatio(luminance, vector.Dot(first, weights));
		float secondRatio = ContrastRatio(luminance, vector.Dot(second, weights));
		if (secondRatio > firstRatio)
			return second;
		return first;
	}

	protected static float ContrastRatio(float a, float b)
	{
		return (Math.Max(a, b) + 0.05) / (Math.Min(a, b) + 0.05);
	}

	static Color CreateColor(int packedColor)
	{
		int red, green, blue;
		UnpackSrgbBytes(packedColor, red, green, blue);
		return Color.FromRGBA(red, green, blue, 255);
	}

	// Enfusion packs ARGB; opaque colors are signed negative integers.
	static void UnpackSrgbBytes(int packedColor, out int red, out int green, out int blue)
	{
		red = (packedColor >> 16) & 255;
		green = (packedColor >> 8) & 255;
		blue = packedColor & 255;
	}

	static vector PackedColorToOklab(int packedColor)
	{
		int red, green, blue;
		UnpackSrgbBytes(packedColor, red, green, blue);
		float r = SrgbToLinear(red / 255.0);
		float g = SrgbToLinear(green / 255.0);
		float b = SrgbToLinear(blue / 255.0);
		float l = Math.Pow(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b, 1.0 / 3.0);
		float m = Math.Pow(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b, 1.0 / 3.0);
		float s = Math.Pow(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b, 1.0 / 3.0);
		return Vector(
			0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
			1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
			0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s
		);
	}

	static bool OklabToPackedColor(float lightness, float greenRed, float blueYellow, out int packedColor)
	{
		float l = lightness + 0.3963377774 * greenRed + 0.2158037573 * blueYellow;
		float m = lightness - 0.1055613458 * greenRed - 0.0638541728 * blueYellow;
		float s = lightness - 0.0894841775 * greenRed - 1.291485548 * blueYellow;
		l = l * l * l;
		m = m * m * m;
		s = s * s * s;
		float r = 4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
		float g = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
		float b = -0.0041960863 * l - 0.7034186147 * m + 1.707614701 * s;
		// Reject out-of-gamut points instead of piling clipped colors onto faces.
		if (r < -0.000001 || r > 1.000001 || g < -0.000001 || g > 1.000001 || b < -0.000001 || b > 1.000001)
			return false;
		packedColor = (255 << 24) | (LinearToByte(r) << 16) | (LinearToByte(g) << 8) | LinearToByte(b);
		return true;
	}

	protected static float SrgbToLinear(float value)
	{
		if (value <= 0.04045)
			return value / 12.92;
		return Math.Pow((value + 0.055) / 1.055, 2.4);
	}

	protected static int LinearToByte(float value)
	{
		value = Math.Clamp(value, 0, 1);
		if (value <= 0.0031308)
			return Math.Round(255.0 * 12.92 * value);
		return Math.Round(255.0 * (1.055 * Math.Pow(value, 1.0 / 2.4) - 0.055));
	}
}
