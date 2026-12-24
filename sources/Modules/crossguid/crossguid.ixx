export module crossguid;

export import "crossguid_includes.h";

export using Guid = xg::Guid;

export namespace xg
{
	// Defined in <Platform>/new_guid.cpp: xg::newGuid() does not work on every platform.
	Guid new_guid();
}
