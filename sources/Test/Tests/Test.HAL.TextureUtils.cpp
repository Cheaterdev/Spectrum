module Test.HAL.TextureUtils;
import RenderSystem;

import HAL;
import Core;
import Generated.UI.Common;

namespace
{
	float half_to_float(uint16_t h)
	{
		uint32_t sign = (uint32_t)(h & 0x8000) << 16;
		uint32_t exp  = (h >> 10) & 0x1f;
		uint32_t mant = h & 0x3ff;
		uint32_t bits;
		if (exp == 0)
		{
			if (mant == 0)
				bits = sign;
			else
			{
				// subnormal: renormalize into a float32 normal
				exp = 127 - 15 + 1;
				while (!(mant & 0x400)) { mant <<= 1; --exp; }
				bits = sign | (exp << 23) | ((mant & 0x3ff) << 13);
			}
		}
		else if (exp == 0x1f)
			bits = sign | 0x7f800000 | (mant << 13);
		else
			bits = sign | ((exp + 127 - 15) << 23) | (mant << 13);
		return std::bit_cast<float>(bits);
	}

	uint8_t unorm8(float c)
	{
		return (uint8_t)std::lround(std::clamp(c, 0.0f, 1.0f) * 255.0f);
	}

	uint8_t linear_to_srgb8(float c)
	{
		c = std::clamp(c, 0.0f, 1.0f);
		return unorm8(c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f);
	}

	// Unsigned small float of R11G11B10_FLOAT: 5-bit exponent (bias 15), no sign.
	float small_float_to_float(uint32_t bits, uint32_t mantissa_bits)
	{
		const uint32_t mant = bits & ((1u << mantissa_bits) - 1);
		const uint32_t exp  = bits >> mantissa_bits;
		const float    frac = float(mant) / float(1u << mantissa_bits);
		if (exp == 0)
			return std::ldexp(frac, -14);
		if (exp == 31)
			return mant ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
		return std::ldexp(1.0f + frac, int(exp) - 15);
	}

	// UI PSOs target the scRGB swapchain (R16G16B16A16_FLOAT, linear). With
	// ui_scale = 1 the shader writes srgb_to_linear(color), so re-encoding to
	// sRGB here reproduces the 8-bit values the golden references hold. HDR
	// output (Tonemapped) goes through a fixed exposure + Reinhard first, so the
	// golden stays a viewable 8-bit PNG.
	HAL::TextureData::ptr float_to_rgba8(const HAL::TextureData& src, const Test::TextureCompare& compare)
	{
		auto encode = [&](float c) -> uint8_t
		{
			switch (compare.float_encoding)
			{
			case Test::FloatEncoding::Encoded:    return unorm8(c);
			case Test::FloatEncoding::Tonemapped: { c = std::max(c, 0.0f) * compare.exposure; return linear_to_srgb8(c / (1.0f + c)); }
			case Test::FloatEncoding::Linear:
			default:                              return linear_to_srgb8(c);
			}
		};

		const bool r11g11b10 = src.format == HAL::Format::R11G11B10_FLOAT;

		auto& in  = src.array[0]->mips[0];
		auto  out = std::make_shared<HAL::TextureData>(1, 1, in->width, in->height, 1, HAL::Format::R8G8B8A8_UNORM);
		auto& dst = out->array[0]->mips[0];

		for (uint y = 0; y < in->height; ++y)
		{
			auto src_row = in->data.data() + (size_t)y * in->width_stride;
			auto dst_row = dst->data.data() + (size_t)y * dst->width_stride;
			for (uint x = 0; x < in->width; ++x)
			{
				float rgba[4];
				if (r11g11b10)
				{
					const uint32_t packed = reinterpret_cast<const uint32_t*>(src_row)[x];
					rgba[0] = small_float_to_float(packed & 0x7FF, 6);
					rgba[1] = small_float_to_float((packed >> 11) & 0x7FF, 6);
					rgba[2] = small_float_to_float(packed >> 22, 5);
					rgba[3] = 1.0f;
				}
				else
				{
					auto px = reinterpret_cast<const uint16_t*>(src_row) + x * 4;
					for (uint c = 0; c < 4; ++c)
						rgba[c] = half_to_float(px[c]);
				}

				for (uint c = 0; c < 3; ++c)
					dst_row[x * 4 + c] = encode(rgba[c]);
				dst_row[x * 4 + 3] = unorm8(rgba[3]);
			}
		}
		return out;
	}
}

namespace Test
{
	void set_ui_target(HAL::CommandList::ptr& list, HAL::Texture2DView& view, vec4 srgb_clear)
	{
		auto to_linear = [](float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); };

		HAL::CompiledRT compiled;
		compiled.table_rtv = view.render_target;
		list->get_graphics().set_rtv(compiled,
			HAL::RTOptions::Default | HAL::RTOptions::ClearColor, 0.0f, 0,
			vec4(to_linear(srgb_clear.x), to_linear(srgb_clear.y), to_linear(srgb_clear.z), srgb_clear.w));

		Slots::UI::DisplayOutput output;
		output.GetUi_scale() = 1.0f;
		list->get_graphics().set(output);
	}

	HAL::TextureData::ptr readback_texture(HAL::TextureResource* tex, uint sub_resource)
	{
		auto& device = RenderSystem::get().get_device();
		auto& tdesc  = tex->get_desc().as_texture();
		uint  width  = tdesc.dimensions.x;
		uint  height = tdesc.dimensions.y ? tdesc.dimensions.y : 1;
		HAL::Format fmt = tdesc.format;

		HAL::TextureData::ptr result;

		auto list   = device.get_upload_list();
		auto future = list->get_copy().read_texture(tex, sub_resource,
			[&](std::span<std::byte> data, HAL::TextureFootprint layout)
			{
				result = HAL::TextureData::from_readback(width, height, fmt, data, layout);
			});
		list->execute_and_wait();
		future.wait();

		return result;
	}

	void check_texture_reference(
		HAL::TextureResource*        tex,
		const std::string&           name,
		const TextureCompare&        compare,
		const std::filesystem::path& reference_dir,
		const std::filesystem::path& results_dir)
	{
		auto actual = readback_texture(tex, compare.sub_resource);
		if (!actual)
			throw TestFailure("check_texture_reference: readback failed for '" + name + "'");

		check_texture_data_reference(actual, name, compare, reference_dir, results_dir);
	}

	void check_texture_data_reference(
		HAL::TextureData::ptr       actual,
		const std::string&           name,
		const TextureCompare&        compare,
		const std::filesystem::path& reference_dir,
		const std::filesystem::path& results_dir)
	{
		if (actual->format == HAL::Format::R16G16B16A16_FLOAT || actual->format == HAL::Format::R11G11B10_FLOAT)
			actual = float_to_rgba8(*actual, compare);

		auto actual_png = actual->to_png();
		if (actual_png.empty())
			throw TestFailure("check_texture_reference: PNG encoding failed for '" + name + "'");

		auto ref_path = reference_dir / (name + ".png");

		// No reference yet: save and pass
		auto ref_file = FileSystem::get().get_file(ref_path);
#ifdef SPECTRUM_PLATFORM_ANDROID
		// The phone's references are the ones pushed from workdir/test_references (build/driver.py android test).
		// Creating one from the phone's own render would pass any test whose output is wrong.
		if (!ref_file)
			throw TestFailure("check_texture_reference: no reference '" + ref_path.string() + "' on the device (was it pushed?)");
#endif
		if (!ref_file)
		{
			std::string png_str(reinterpret_cast<const char*>(actual_png.data()), actual_png.size());
			FileSystem::get().save_data(ref_path, png_str);
			Log::get() << Log::level_info << "[TEXTURE] Saved new reference: " << ref_path.string() << Log::endl;
			return;
		}

		// Load and decode reference
		auto ref_bytes = ref_file->load_all();
		auto reference = HAL::TextureData::from_png(ref_bytes.data(), ref_bytes.size());
		if (!reference)
			throw TestFailure("check_texture_reference: failed to decode reference PNG for '" + name + "'");

		// Decode actual back to RGBA8 so both sides are in the same space
		auto actual_rgba = HAL::TextureData::from_png(actual_png.data(), actual_png.size());
		if (!actual_rgba)
			throw TestFailure("check_texture_reference: failed to decode actual PNG for '" + name + "'");

		if (actual_rgba->width != reference->width || actual_rgba->height != reference->height)
		{
			throw TestFailure("check_texture_reference: size mismatch for '" + name + "' "
				"(actual " + std::to_string(actual_rgba->width) + "x" + std::to_string(actual_rgba->height) +
				" vs ref "  + std::to_string(reference->width)  + "x" + std::to_string(reference->height)  + ")");
		}

		auto& act_data = actual_rgba->array[0]->mips[0]->data;
		auto& ref_data = reference->array[0]->mips[0]->data;

		uint mismatch_pixels = 0;

		auto diff_td = std::make_shared<HAL::TextureData>(
			1, 1, actual_rgba->width, actual_rgba->height, 1, HAL::Format::R8G8B8A8_UNORM);
		auto& diff_data = diff_td->array[0]->mips[0]->data;

		size_t pixel_count = (size_t)actual_rgba->width * actual_rgba->height;
		// Bytes per pixel may differ: e.g. actual is RGBA8 (4) but an old reference
		// was saved as greyscale R8 (1). Use separate strides per side and compare
		// only the channels present on both (capped at 3 to skip alpha).
		size_t bpp_act = act_data.size() / pixel_count;
		size_t bpp_ref = ref_data.size() / pixel_count;
		size_t ch      = std::min({ bpp_act, bpp_ref, (size_t)3 });

		for (size_t p = 0; p < pixel_count; ++p)
		{
			int max_diff = 0;
			bool pixel_mismatch = false;
			for (size_t c = 0; c < ch; ++c)
			{
				int d = std::abs((int)(uint8_t)act_data[p * bpp_act + c]
							   - (int)(uint8_t)ref_data[p * bpp_ref + c]);
				if (d > max_diff) max_diff = d;
				if (d > (int)compare.tolerance)
					pixel_mismatch = true;
			}
			uint8_t brightness = (uint8_t)std::min(255, max_diff * 4);
			diff_data[p * 4 + 0] = brightness;
			diff_data[p * 4 + 1] = brightness;
			diff_data[p * 4 + 2] = brightness;
			diff_data[p * 4 + 3] = 255;
			if (pixel_mismatch)
				++mismatch_pixels;
		}

		if (mismatch_pixels == 0)
			return;

		const auto allowed_pixels = (size_t)(compare.max_mismatch_fraction * (double)pixel_count);
		if (mismatch_pixels <= allowed_pixels)
		{
			// Within this test's budget: pass, but keep the drift visible.
			Log::get() << Log::level_warning
				<< "[TEXTURE] '" << name << "': " << mismatch_pixels << " / " << pixel_count
				<< " pixels differ (within allowed " << allowed_pixels << ")" << Log::endl;
			return;
		}

		// Save artefacts on failure
		auto save_png = [&](const std::filesystem::path& path, const std::vector<uint8_t>& png)
		{
			std::string s(reinterpret_cast<const char*>(png.data()), png.size());
			FileSystem::get().save_data(path, s);
		};

		save_png(results_dir / (name + "_actual.png"), actual_png);

		auto diff_png = diff_td->to_png();
		if (!diff_png.empty())
			save_png(results_dir / (name + "_diff.png"), diff_png);

		Log::get() << Log::level_error
			<< "[TEXTURE] Mismatch '" << name << "': "
			<< mismatch_pixels << " / " << pixel_count << " pixels differ"
			<< " | actual -> " << (results_dir / (name + "_actual.png")).string()
			<< " | diff -> "   << (results_dir / (name + "_diff.png")).string()
			<< Log::endl;

		throw TestFailure("Texture mismatch: '" + name + "' ("
			+ std::to_string(mismatch_pixels) + "/" + std::to_string(pixel_count)
			+ " pixels differ, allowed " + std::to_string(allowed_pixels)
			+ ", see " + results_dir.string() + "/)");
	}
}
