export module Core:LogArchive;

import stl.core;
import cereal;
import :Utils;

export
{
	// Prints a serializable object as text, for the log.
	// Not CEREAL_REGISTER_ARCHIVE'd: every REGISTER_TYPE'd class would be compiled for logging too. It only means
	// that a polymorphic pointer cannot be logged through it.
	class SimpleLogArchive : public cereal::OutputArchive<SimpleLogArchive>, public cereal::traits::TextArchive
	{
		std::ostream& os;
		unsigned int depth = 0;
		bool serial = false;   // something is on this line already: the next value goes after a comma
		bool first = true;
		bool equal = false;    // between a name and its value

		void new_line()
		{
			if (first)
			{
				first = false;
				return;
			}
			os << std::endl;
			for (unsigned int i = 0; i < depth; ++i)
				os << "        ";
		}

		void begin_value()
		{
			if (!serial && !equal) new_line();
			if (serial) os << ", ";
			serial = true;
		}
	public:
		static constexpr bool pretty = true;

		SimpleLogArchive(std::ostream& os) : cereal::OutputArchive<SimpleLogArchive>(this), os(os) {}

		template<enum_type T>
		void save(const T& t)
		{
			begin_value();
			os << magic_enum::enum_name(t);
		}

		template<arithmetic T>
		void save(const T& t)
		{
			begin_value();
			os << t;
		}

		void save(const std::string& t)
		{
			begin_value();
			os << "\"" << t << "\"";
		}

		void save(const std::wstring& t)
		{
			save(convert(t));
		}

		template<class T>
		void save(const cereal::NameValuePair<T>& t);

		template<class T>
		SimpleLogArchive& operator<<(const T& t)
		{
			(*this)(t);
			return *this;
		}
	};

	template<arithmetic T>
	void serialize(SimpleLogArchive& archive, T& m)
	{
		archive.save(m);
	}

	template<class T>
	void serialize(SimpleLogArchive& archive, cereal::NameValuePair<T>& m)
	{
		if (std::strcmp(m.name, "cereal_class_version") == 0) return;
		archive.save(m);
	}

	template<class T>
	void serialize(SimpleLogArchive&, cereal::SizeTag<T>&)
	{
	}

	void serialize(SimpleLogArchive& archive, std::wstring& m)
	{
		archive.save(m);
	}

	void serialize(SimpleLogArchive& archive, std::string& m)
	{
		archive.save(m);
	}

	template<typename C, typename T>
	concept CanSave = requires(C c, T t)
	{
		c.save(t);
	};

} // end export: Clang rejects an out-of-class member definition inside `export { }`

template<class T>
void SimpleLogArchive::save(const cereal::NameValuePair<T>& t)
{
	new_line();

	if (serial) os << ", ";
	if constexpr (CanSave<SimpleLogArchive, T>)
	{
		os << t.name << " = ";
		serial = false;
		equal = true;
		save(t.value);
		equal = false;
	}
	else
	{
		std::string type_name = typeid(T).name();

		if (type_name.rfind("class std::variant", 0) == 0)
			type_name = "std::variant<...>";

		os << t.name << " = " << type_name;
		new_line();
		os << "{";

		depth++;
		serial = false;
		(*this)(t.value);
		depth--;

		new_line();
		os << "}";
	}
	serial = true;
}
