#include "Parsed.h"
Parsed parse(std::wstring filename);

// Parses in-memory text (an unsaved editor buffer); `file` is only used for
// diagnostic locations.
Parsed parse_text(const std::string& text, const std::string& file);

// Every .prism file under `sources`, each kept next to the code it describes.
// Sorted by file name only so that moving a file leaves the generated output
// unchanged. Any order is valid: links and IDs are resolved after merging.
std::vector<std::filesystem::path> find_prism_files(const std::filesystem::path& sources);

// Every keyword literal in PrismGrammar.h, for completion.
std::vector<std::string> sig_keywords();
