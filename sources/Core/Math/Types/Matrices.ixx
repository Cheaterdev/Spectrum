export module Core:Math.Matrices;

import stl.core;
import :Math.Quaternion;
import :Math.Vectors;
import :Math.Constants;
import :Serialization;

export
{
	template<typename matrix_type>
	class matrix : public matrix_type
	{
		using format = typename matrix_type::format;
		using matrix_type::rows;
		using matrix_type::N;
		using matrix_type::M;

		template<class T2>
		int set_internal(int i, T2 d) requires(std::is_scalar_v<T2>)
		{
			matrix_type::elems[i++] = static_cast<typename matrix_type::format>(d);
			return i;
		}

		template<class D, class C, class ...Args>
		int set_internal(int i, D d, C c, Args ...args)
		{
			return set_internal(set_internal(i, d), c, args...);
		}

		int set_internal(int)
		{
			return 0;
		}
	public:
		using type = matrix<matrix_type>;

		matrix() {};
		matrix(const matrix&) = default;
		matrix& operator=(const matrix&) = default;

		template<class ...Args>
		matrix(Args ...args)
		{
			set_internal(0, args...);
		}

		matrix& zero_matrix()
		{
			for (int i = 0; i < matrix_type::elems.size(); i++)
				matrix_type::elems[i] = 0;

			return *this;
		}

		format* raw()
		{
			return &rows[0][0];
		}

		typename matrix_type::row_format& operator[](unsigned int i) { return rows[i]; }
		const typename matrix_type::row_format& operator[](unsigned int i) const { return rows[i]; }

		typename matrix_type::row_format get_row(unsigned int i) const { return rows[i]; }

		typename matrix_type::column_format get_column(unsigned int j) const
		{
			typename matrix_type::column_format v;

			for (int i = 0; i < M; ++i)
				v[i] = rows[i][j];

			return v;
		}

		const format& operator()(unsigned int i, unsigned int j) const
		{
			return rows[i][j];
		}

		format& operator()(unsigned int i, unsigned int j)
		{
			return rows[i][j];
		}

		inline matrix operator+(const matrix& m) const
		{
			matrix result;

			for (int i = 0; i < M; ++i)
				result[i] = rows[i] + m[i];

			return result;
		}

		inline matrix operator-(const matrix& m) const
		{
			matrix result;

			for (int i = 0; i < M; ++i)
				result[i] = rows[i] - m[i];

			return result;
		}

		inline matrix operator-() const
		{
			matrix result;

			for (size_t i = 0; i < matrix_type::elems.size(); i++)
				result.elems[i] = -matrix_type::elems[i];

			return result;
		}

		inline matrix& operator+=(const matrix& m)
		{
			for (int i = 0; i < M; ++i)
				rows[i] += m[i];

			return *this;
		}

		inline matrix& operator-=(const matrix& m)
		{
			for (int i = 0; i < M; ++i)
				rows[i] -= m[i];

			return *this;
		}

		inline matrix operator*(const matrix& m) const requires(matrix_type::N == matrix_type::M)
		{
			matrix r;
			r.zero_matrix();

			for (int i = 0; i < N; i++)
				for (int j = 0; j < N; j++)
					for (int k = 0; k < N; k++)
						r(i, j) += (*this)(i, k) * m(k, j);

			return r;
		}

		inline matrix& operator*=(const matrix& m) requires(matrix_type::N == matrix_type::M)
		{
			matrix r;
			r.zero_matrix();

			for (int i = 0; i < N; i++)
				for (int j = 0; j < N; j++)
					for (int k = 0; k < N; k++)
						r(i, j) += (*this)(i, k) * m(k, j);

			*this = r;
			return *this;
		}

		bool operator!=(const matrix& m) const
		{
			for (size_t i = 0; i < matrix_type::elems.size(); i++)
				if (matrix_type::elems[i] != m.elems[i])
					return true;

			return false;
		}

#include "matrix4_functions.h"

		using matrix_type::get_typename;
	private:
		SERIALIZE_PRETTY()
		{
			ar& NP("elems", matrix_type::rows);
		}

		SERIALIZE()
		{
			ar& NP("elems", matrix_type::elems);
		}
	};

	template<typename matrix_type>
	inline matrix<matrix_type> operator*(float n, const matrix<matrix_type>& m)
	{
		matrix<matrix_type> result;

		for (int i = 0; i < matrix_type::M; ++i)
			result[i] = n * m[i];

		return result;
	}

	template<typename matrix_type>
	inline matrix<matrix_type> operator*(const matrix<matrix_type>& m, float n)
	{
		matrix<matrix_type> result;

		for (int i = 0; i < matrix_type::M; ++i)
			result[i] = n * m[i];

		return result;
	}

	// M rows of N elements each.
	template<int _N, int _M, typename data_type>
	class matrix_data_t
	{
	public:
		static constexpr int N = _N;
		static constexpr int M = _M;
		typedef data_type format;
		typedef vector_t<vector_data_t<format, N>> row_format;
		typedef vector_t<vector_data_t<format, M>> column_format;

		union
		{
			struct
			{
				vector_t<vector_data_t<format, N>> rows[M];
			};
			struct
			{
				std::array<format, N * M> elems;
			};
		};

		matrix_data_t() {};

		static std::string get_typename()
		{
			static const std::string name = "mat" + std::to_string(N) + "x" + std::to_string(M);

			return name;
		}
	};

	template<typename data_type>
	class matrix_data_4x4_t
	{
	public:
		static constexpr int N = 4;
		static constexpr int M = 4;
		typedef data_type format;
		typedef vector_t<vector_data_t<format, 4>> row_format;
		typedef vector_t<vector_data_t<format, 4>> column_format;

		matrix_data_4x4_t() {};

		union
		{
			struct
			{
				row_format rows[M];
			};
			struct
			{
				format a11, a12, a13, a14,
					a21, a22, a23, a24,
					a31, a32, a33, a34,
					a41, a42, a43, a44;
			};
			struct
			{
				std::array<format, N * M> elems;
			};
		};

		static std::string get_typename()
		{
			static const std::string name = "mat" + std::to_string(N) + "x" + std::to_string(M);

			return name;
		}
	};

	using mat4x4 = matrix<matrix_data_4x4_t<float>>;
	using mat4x3 = matrix<matrix_data_t<3, 4, float>>;
	using mat3x4 = matrix<matrix_data_t<4, 3, float>>;
	using float4x4 = mat4x4;

	template<typename VectorFormatIn, typename MatrixFormat>
	auto operator*(const vector_t<VectorFormatIn>& v, const matrix<MatrixFormat>& m) requires(VectorFormatIn::N == MatrixFormat::M)
	{
		const int N = MatrixFormat::N;
		const int M = MatrixFormat::M;
		typedef typename MatrixFormat::format format;
		vector_t<vector_data_t<format, N>> result;

		for (int i = 0; i < N; ++i)
		{
			result[i] = 0;

			for (int j = 0; j < M; ++j)
				result[i] += v[j] * m[j][i];
		}

		return result;
	}

	template<typename T, typename T2>
	vector_t<vector_data_t<T, 3>> operator*(vector_t<vector_data_t<T, 3>> v, matrix<matrix_data_4x4_t<T2>> m)
	{
		vector_t<vector_data_t<T, 4>> data(v, 1);
		data = data * m;
		return vector_t<vector_data_t<T, 3>>(data.xyz) / data[3];
	}
}
