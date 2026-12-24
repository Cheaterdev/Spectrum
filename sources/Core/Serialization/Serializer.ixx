export module Core:Serializer;

export import :Serialization;
import :Log;
import :Utils;
import :Hash;

import :Data;

using iarchive = serialization_iarchive;
using oarchive = serialization_oarchive;

export
{
	class serializer
	{
	public:
		class serialization_istream
		{
			std::string data;
			std::shared_ptr<std::istringstream> stream;
			std::shared_ptr<iarchive> archive;

		public:
			serialization_istream(std::string data, unsigned int offset)
			{
				this->data = data.substr(offset);
				stream.reset(new std::istringstream(this->data, std::ios::binary | std::ios::in));
				archive.reset(new iarchive(*stream));
			}

			serialization_istream(std::istream& stream, unsigned int offset)
			{
				stream.seekg(offset, std::ios::beg);
				archive.reset(new iarchive(stream));
			}

			serialization_istream(std::istream& stream)
			{
				archive.reset(new iarchive(stream));
			}

			template<class T>
			serialization_istream& operator>>(T& data)
			{
				(*archive) >> data;
				return *this;
			}
		};

		class serialization_ostream
		{
			std::ostringstream stream;
			oarchive archive;

		public:
			serialization_ostream() : stream(std::ios::binary | std::ios::out), archive(stream) {}

			template<class T>
			serialization_ostream& operator<<(const T& data)
			{
				archive << data;
				return *this;
			}

			std::string str()
			{
				return stream.str();
			}
		};

		static std::string serialize(serialization_ostream& stream, bool compress = false)
		{
			std::string result;

			if (compress)
				result = data_packer::pack(stream.str());
			else
			{
				result.resize(sizeof(uint32_t), 0);
				result += stream.str();
			}

			return result;
		}

		template<class T>
		static std::string serialize(const T& object, bool compress = false)
		{
			std::ostringstream stream(std::ios::binary | std::ios::out);
			oarchive oa(stream);

			try
			{
				oa << object;
			}
			catch (const serialization_exception& e)
			{
				Log::get().crash_error("Serialization", e.what());
				return "";
			}

			std::string result;

			if (compress)
				result = data_packer::pack(stream.str());
			else
			{
				result.resize(sizeof(uint32_t), 0);
				result += stream.str();
			}

			return result;
		}

		template<class T>
		static std::string serialize_simple(const T& object)
		{
			std::ostringstream stream(std::ios::binary | std::ios::out);
			oarchive oa(stream);

			try
			{
				oa << object;
			}
			catch (const serialization_exception& e)
			{
				Log::get().crash_error("Serialization", e.what());
				return "";
			}

			return stream.str();
		}

		template<class T>
		static std::string to_json(const T& object)
		{
			std::ostringstream stream(std::ios::out);
			SimpleLogArchive oa(stream);

			try
			{
				oa << object;
			}
			catch (const serialization_exception& e)
			{
				Log::get().crash_error("Serialization", e.what());
				return "";
			}

			return stream.str();
		}

		template<class T>
		static std::shared_ptr<T> deserialize(const std::string& data)
		{
			if (data.size() < sizeof(uint32_t))
				return std::shared_ptr<T>();

			try
			{
				std::shared_ptr<T> obj(new T());
				get_stream(data) >> *obj;
				return obj;
			}
			catch (const serialization_exception& e)
			{
				Log::get().crash_error("Serialization", e.what());
			}

			return std::shared_ptr<T>();
		}

		template<class T>
		static std::shared_ptr<T> deserialize(std::istream& s)
		{
			try
			{
				std::shared_ptr<T> obj(new T());
				get_stream(s) >> *obj;
				return obj;
			}
			catch (const serialization_exception& e)
			{
				Log::get().crash_error("Serialization", e.what());
			}

			return std::shared_ptr<T>();
		}

		template<class T>
		static void deserialize(const std::string& data, T& obj)
		{
			if (data.size() < sizeof(uint32_t))
				return;

			try
			{
				get_stream(data) >> obj;
			}
			catch (const serialization_exception& e)
			{
				Log::get().crash_error("Serialization", e.what());
			}
		}

		template<class T>
		static void deserialize_simple(std::istream& data, T& obj)
		{
			try
			{
				get_stream(data) >> obj;
			}
			catch (const serialization_exception& e)
			{
				Log::get().crash_error("Serialization", e.what());
			}
		}

		template<class T>
		static std::shared_ptr<T> deserialize_ptr(const std::string& data)
		{
			if (data.size() < sizeof(uint32_t))
				return std::shared_ptr<T>();

			try
			{
				std::shared_ptr<T> obj;
				get_stream(data) >> obj;
				return obj;
			}
			catch (const serialization_exception& e)
			{
				Log::get().crash_error("Serialization", e.what());
			}

			return std::shared_ptr<T>();
		}

		static serialization_istream get_stream(const std::string& data)
		{
			// Fixed 32-bit header: `unsigned long` is 4 bytes on Windows but 8 on Android, which would
			// change every stream hash (shader cache names) and misread files written on the other platform.
			uint32_t S = *reinterpret_cast<uint32_t*>(const_cast<char*>(data.data()));

			if (S)
				return serialization_istream(data_packer::unpack(data), 0);

			return serialization_istream(data, sizeof(uint32_t));
		}

		static serialization_istream get_stream(std::istream& stream)
		{
			uint32_t S = 0;
			stream.read(reinterpret_cast<char*>(&S), sizeof(S));

			return serialization_istream(stream);
		}

		template<class T>
		static std::shared_ptr<T> clone(const T& obj)
		{
			return deserialize<T>(serialize(obj));
		}
	};

	template<class T>
	std::string to_string(const T& elem)
	{
		std::stringstream s;
		s << elem;
		return s.str();
	}

	template<class T>
	class binary_data
	{
		std::shared_ptr<T> data;
		std::string packed_data;
	private:
		SERIALIZE()
		{
			if (data && Archive::is_saving::value)
				packed_data = serializer::serialize(*data);

			ar& NVP(packed_data);
		}

	public:
		std::function<void(std::shared_ptr<T>)> on_create;
		binary_data() = default;
		binary_data(const std::shared_ptr<T>& _data) : data(_data) {}

		void test()
		{
			if (data)
				packed_data = serializer::serialize(data);

			data = serializer::deserialize_ptr<T>(packed_data);
		}

		std::shared_ptr<T> get()
		{
			if (!data)
			{
				data = serializer::deserialize<T>(packed_data);

				if (data)
				{
					packed_data.clear();

					if (on_create)
						on_create(data);
				}
			}

			return data;
		}
	};

	class hasher
	{
	public:
		static std::string hash(std::string_view str)
		{
			return to_string(crc32(str));
		}

		template<non_string T>
		static std::string hash(const T& obj)
		{
			return hash(serializer::serialize(obj));
		}

		// For names of cache files, where 32 bits collide too easily. hash() stays as it is: the GUIDs of engine assets are
		// made from it.
		template<non_string T>
		static std::string file_name(const T& obj)
		{
			return std::format("{:016x}", fnv1a64(serializer::serialize(obj)));
		}
	};
}
