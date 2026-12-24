export module Core:LogArchive;

import stl.core;
import cereal;
import :Utils;

export
{
	// Prints a serializable object as text, for the log.
	// Not CEREAL_REGISTER_ARCHIVE'd: every REGISTER_TYPE'd class would be compiled for logging too. It only means
	// that a polymorphic pointer cannot be logged through it.
	class simple_log_archive : public cereal::OutputArchive<simple_log_archive>, public cereal::traits::TextArchive
	{
		std::ostream& m_os;
		unsigned int m_depth = 0;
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
			m_os << std::endl;
			for (unsigned int i = 0; i < m_depth; ++i)
				m_os << "        ";
		}

		void begin_value()
		{
			if (!serial && !equal) new_line();
			if (serial) m_os << ", ";
			serial = true;
		}
	public:
		static constexpr bool PRETTY = true;

		simple_log_archive(std::ostream& os) : cereal::OutputArchive<simple_log_archive>(this), m_os(os) {}

		template<Enum T>
		void save(const T& t)
		{
			begin_value();
			m_os << magic_enum::enum_name(t);
		}

		template<arithmetic T>
		void save(const T& t)
		{
			begin_value();
			m_os << t;
		}

		void save(const std::string& t)
		{
			begin_value();
			m_os << "\"" << t << "\"";
		}

		void save(const std::wstring& t)
		{
			save(convert(t));
		}

		template<class T>
		void save(const cereal::NameValuePair<T>& t);

		template<class T>
		simple_log_archive& operator<<(const T& t)
		{
			(*this)(t);
			return *this;
		}
	};

	template<arithmetic T>
	void serialize(simple_log_archive& archive, T& m)
	{
		archive.save(m);
	}

	template<class T>
	void serialize(simple_log_archive& archive, cereal::NameValuePair<T>& m)
	{
		if (std::strcmp(m.name, "cereal_class_version") == 0) return;
		archive.save(m);
	}

	template<class T>
	void serialize(simple_log_archive&, cereal::SizeTag<T>&)
	{
	}

	void serialize(simple_log_archive& archive, std::wstring& m)
	{
		archive.save(m);
	}

	void serialize(simple_log_archive& archive, std::string& m)
	{
		archive.save(m);
	}

	template<typename C, typename T>
	concept can_save = requires(C c, T t)
	{
		c.save(t);
	};

} // end export: Clang rejects an out-of-class member definition inside `export { }`

template<class T>
void simple_log_archive::save(const cereal::NameValuePair<T>& t)
{
	new_line();

	if (serial) m_os << ", ";
	if constexpr (can_save<simple_log_archive, T>)
	{
		m_os << t.name << " = ";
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

		m_os << t.name << " = " << type_name;
		new_line();
		m_os << "{";

		m_depth++;
		serial = false;
		(*this)(t.value);
		m_depth--;

		new_line();
		m_os << "}";
	}
	serial = true;
}
