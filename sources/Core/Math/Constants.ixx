export module Core:Math.Constants;

import stl.core;

export
{
	namespace math
	{
		const float eps2 = 0.001f;
		const float eps4 = 0.00001f;
		const float eps6 = 0.0000001f;
		const float eps8 = 0.000000001f;
		const float eps10 = 0.00000000001f;
		const float eps12 = 0.0000000000001f;

		const float pi = 3.141592653589793238462643383279f;
		const float e = 2.718281828459045235360287471352f;
		const float rad_to_deg = 180 / pi;
		const float deg_to_rad = pi / 180;

		const float half_pi = pi / 2.0f;
		const float two_pi = pi * 2.0f;

		template<class T>
		T clamp(const T& n, const T& min, const T& max)
		{
			return std::min(std::max(n, min), max);
		}

		template<class T>
		T saturate(const T& n)
		{
			return clamp(n, static_cast<T>(0), static_cast<T>(1));
		}

		inline float sin(const float angle)
		{
			return std::sin(angle);
		}

		inline float cos(const float angle)
		{
			return std::cos(angle);
		}

		inline float asin(const float angle)
		{
			return std::asin(angle);
		}

		inline float acos(const float angle)
		{
			return std::acos(angle);
		}

		template<class A, class B>
		auto pow(A a, B b)
		{
			return std::pow(a, b);
		}

		template<class A>
		auto sqrt(A a)
		{
			return std::sqrt(a);
		}

		template<typename T>
		inline T align_up_with_mask(T value, size_t mask)
		{
			return (T)(((size_t)value + mask) & ~mask);
		}

		template<typename T>
		inline T align_down_with_mask(T value, size_t mask)
		{
			return (T)((size_t)value & ~mask);
		}

		template<typename T>
		inline T align_up(T value, size_t alignment)
		{
			ASSERT((alignment & (alignment - 1)) == 0);
			return align_up_with_mask(value, alignment - 1);
		}

		template<typename T>
		inline T round_up(T num, size_t factor)
		{
			return static_cast<T>(num + factor - 1 - (num + factor - 1) % factor);
		}

		template<typename T>
		inline T align_down(T value, size_t alignment)
		{
			return align_down_with_mask(value, alignment - 1);
		}

		template<typename T>
		inline bool is_aligned(T value, size_t alignment)
		{
			return 0 == (size_t(value) & (alignment - 1));
		}

		template<typename T>
		inline T divide_by_multiple(T value, size_t alignment)
		{
			return (T)((value + alignment - 1) / alignment);
		}
	}
}
