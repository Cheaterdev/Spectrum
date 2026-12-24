export module HAL:Descriptors;

import :Types;
import :Format;
import Core;

export namespace HAL
{
	// TODO: probably shoud not be used at all -> use hlsl direct mappings instead
	namespace Views
	{

		struct Null
		{
			
		};
		struct DepthStencil
		{
			struct Texture1D
			{
				uint mip_slice;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
				}
			};

			struct Texture1DArray
			{
				uint mip_slice;
				uint first_array_slice;
				uint array_size;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
				}
			};

			struct Texture2D
			{
				uint mip_slice;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
				}
			};

			struct Texture2DArray
			{
				uint mip_slice;
				uint first_array_slice;
				uint array_size;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
				}
			};

			struct Texture2DMS
			{
				uint unused;

			private:
				SERIALIZE()
				{

				}
			};

			struct Texture2DMSArray
			{
				uint first_array_slice;
				uint array_size;

			private:
				SERIALIZE()
				{
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
				}
			};

			enum class Flags : uint
			{
				None,
				ReadOnlyDepth,
				ReadOnlyStencil
			};
			friend void enum_flags(Flags);

			std::shared_ptr<Resource> resource;
			Format format;
			Flags flags;

			std::variant<Texture1D, Texture1DArray, Texture2D, Texture2DArray, Texture2DMS, Texture2DMSArray> view;

		private:
			SERIALIZE()
			{
				ar& NVP(resource);
				ar& NVP(format);
				ar& NVP(flags);
				ar& NVP(view);
			}
		};

		struct ShaderResource
		{
			struct Buffer
			{
				uint64 first_element;
				uint num_elements;
				uint structure_byte_stride;
				bool raw;

			private:
				SERIALIZE()
				{
					ar& NVP(first_element);
					ar& NVP(num_elements);
					ar& NVP(structure_byte_stride);
					ar& NVP(raw);
				}
			};

			struct Texture1D
			{
				uint most_detailed_mip;
				uint mip_levels;
				float resource_min_lod_clamp;

			private:
				SERIALIZE()
				{
					ar& NVP(most_detailed_mip);
					ar& NVP(mip_levels);
					ar& NVP(resource_min_lod_clamp);
				}
			};

			struct Texture1DArray
			{
				uint most_detailed_mip;
				uint mip_levels;
				uint first_array_slice;
				uint array_size;
				float resource_min_lod_clamp;

			private:
				SERIALIZE()
				{
					ar& NVP(most_detailed_mip);
					ar& NVP(mip_levels);
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
					ar& NVP(resource_min_lod_clamp);
				}
			};

			struct Texture2D
			{
				uint most_detailed_mip;
				uint mip_levels;
				uint plane_slice;
				float resource_min_lod_clamp;

			private:
				SERIALIZE()
				{
					ar& NVP(most_detailed_mip);
					ar& NVP(mip_levels);
					ar& NVP(resource_min_lod_clamp);
				}
			};

			struct Texture2DArray
			{
				uint most_detailed_mip;
				uint mip_levels;
				uint first_array_slice;
				uint array_size;
				uint plane_slice;
				float resource_min_lod_clamp;

			private:
				SERIALIZE()
				{
					ar& NVP(most_detailed_mip);
					ar& NVP(mip_levels);
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
					ar& NVP(plane_slice);
					ar& NVP(resource_min_lod_clamp);
				}
			};

			struct Texture3D
			{
				uint most_detailed_mip;
				uint mip_levels;
				float resource_min_lod_clamp;

			private:
				SERIALIZE()
				{
					ar& NVP(most_detailed_mip);
					ar& NVP(mip_levels);
					ar& NVP(resource_min_lod_clamp);
				}
			};

			struct Cube
			{
				uint most_detailed_mip;
				uint mip_levels;
				float resource_min_lod_clamp;

			private:
				SERIALIZE()
				{
					ar& NVP(most_detailed_mip);
					ar& NVP(mip_levels);
					ar& NVP(resource_min_lod_clamp);
				}
			};

			struct CubeArray
			{
				uint most_detailed_mip;
				uint mip_levels;
				uint first_2d_array_face;
				uint num_cubes;
				float resource_min_lod_clamp;

			private:
				SERIALIZE()
				{
					ar& NVP(most_detailed_mip);
					ar& NVP(mip_levels);
					ar& NVP(first_2d_array_face);
					ar& NVP(num_cubes);
					ar& NVP(resource_min_lod_clamp);
				}
			};

			struct Texture2DMS
			{
				uint unused;

			private:
				SERIALIZE()
				{
				}
			};

			struct Texture2DMSArray
			{
				uint first_array_slice;
				uint array_size;

			private:
				SERIALIZE()
				{
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
				}
			};

			struct Raytracing
			{
				uint offset_in_bytes;

			private:
				SERIALIZE()
				{
					ar& NVP(offset_in_bytes);
				}
			};

			std::shared_ptr<Resource> resource;
			Format format;
			//uint Shader4ComponentMapping;
			std::variant<Buffer, Texture1D, Texture1DArray, Texture2D, Texture2DArray, Texture3D, Texture2DMS, Texture2DMSArray, Cube, CubeArray, Raytracing> view;
		private:
			SERIALIZE()
			{
				ar& NVP(resource);
				ar& NVP(format);
				ar& NVP(view);
			}

		};

	

		struct RenderTarget
		{

			struct Buffer
			{
				uint64 first_element;
				uint num_elements;

			private:
				SERIALIZE()
				{
					ar& NVP(first_element);
					ar& NVP(num_elements);
				}
			};

			struct Texture1D
			{
				uint mip_slice;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
				}
			};

			struct Texture1DArray
			{
				uint mip_slice;
				uint first_array_slice;
				uint array_size;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
				}
			};

			struct Texture2D
			{
				uint mip_slice;
				uint plane_slice;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(plane_slice);
				}
			};

			struct Texture2DMS
			{
				uint unused;

			private:
				SERIALIZE()
				{
				}
			};

			struct Texture2DArray
			{
				uint mip_slice;
				uint first_array_slice;
				uint array_size;
				uint plane_slice;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
					ar& NVP(plane_slice);
				}
			};

			struct Texture2DMSArray
			{
				uint first_array_slice;
				uint array_size;

			private:
				SERIALIZE()
				{
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
				}
			};

			struct Texture3D
			{
				uint mip_slice;
				uint first_w_slice;
				uint w_size;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(first_w_slice);
					ar& NVP(w_size);
				}
			};

			std::shared_ptr<Resource> resource;
			Format format;
			std::variant < Buffer, Texture1D, Texture1DArray, Texture2D, Texture2DArray, Texture2DMS, Texture2DMSArray, Texture3D > view;

		private:
			SERIALIZE()
			{
				ar& NVP(resource);
				ar& NVP(format);
				ar& NVP(view);
			}
		};

		struct ConstantBuffer
		{
			std::shared_ptr<Resource> resource;
			uint64 offset_in_bytes;
			uint size_in_bytes;

		private:
			SERIALIZE()
			{
				ar& NVP(resource);
				ar& NVP(offset_in_bytes);
				ar& NVP(size_in_bytes);
			}
		};

		struct UnorderedAccess
		{
			struct Buffer
			{
				uint first_element;
				uint num_elements;
				uint structure_byte_stride;
				bool raw;
				uint64 counter_offset_in_bytes;
				std::shared_ptr<Resource> counter_resource;

			private:
				SERIALIZE()
				{
					ar& NVP(first_element);
					ar& NVP(num_elements);
					ar& NVP(structure_byte_stride);
					ar& NVP(raw);
					ar& NVP(counter_offset_in_bytes);
					ar& NVP(counter_resource);
				}
			};

			struct Texture1D
			{
				uint mip_slice;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
				}
			};

			struct Texture1DArray
			{
				uint mip_slice;
				uint first_array_slice;
				uint array_size;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
				}
			};

			struct Texture2D
			{
				uint mip_slice;
				uint plane_slice;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(plane_slice);
				}
			};

			struct Texture2DArray
			{
				uint mip_slice;
				uint first_array_slice;
				uint array_size;
				uint plane_slice;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(first_array_slice);
					ar& NVP(array_size);
					ar& NVP(plane_slice);
				}
			};

			struct Texture3D
			{
				uint mip_slice;
				uint first_w_slice;
				uint w_size;

			private:
				SERIALIZE()
				{
					ar& NVP(mip_slice);
					ar& NVP(first_w_slice);
					ar& NVP(w_size);
				}
			};

			struct TextureFeedback
			{
				std::shared_ptr<Resource> paired_resource;

			private:
				SERIALIZE()
				{
					ar& NVP(paired_resource);
				}
			};


			std::shared_ptr<Resource> resource;
			Format format;
			std::variant<Buffer, Texture1D, Texture1DArray, Texture2D, Texture2DArray, Texture3D, TextureFeedback> view;


		private:
			SERIALIZE()
			{
				ar& NVP(resource);
				ar& NVP(format);
				ar& NVP(view);
			}

		};

		struct IndexBuffer
		{
			Format format;
			uint64	size_in_bytes =0;
			uint64 offset_in_bytes=0;
			std::shared_ptr<Buffer> resource = nullptr;
		private:
			SERIALIZE()
			{
				ar& NVP(format);
				ar& NVP(size_in_bytes);
				ar& NVP(offset_in_bytes);

				ar& NVP(resource);
			}
		};
	
		template <class T> concept ViewTemplate = 
			std::is_same_v<T, UnorderedAccess>
			|| std::is_same_v<T, ConstantBuffer>
			|| std::is_same_v<T, RenderTarget>
			|| std::is_same_v<T, DepthStencil>
			|| std::is_same_v<T, ShaderResource>
			|| std::is_same_v<T, Null>;

	}

}