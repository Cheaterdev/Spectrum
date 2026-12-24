export module TextEngine;

import Core;
import HAL;

// Skribidi-backed text: shaping, bidi, fallback fonts and a glyph atlas.
//
// Threading: layout and atlas requests (build) run on the thread that walks the
// UI tree, atlas uploads (upload) in UI_PreDraw's single command list, and
// draws from any of UI_Render's parallel lists. Skribidi's atlas is not
// thread-safe and its UVs are handed out before the glyph is rasterized, so
// every glyph a draw can see must have been requested and uploaded before
// UI_Render starts -- which is what this split guarantees.
//
// All positions are relative to the top-left of the laid-out text's bounds.
export namespace Text
{
    enum class Weight
    {
        Light,
        Normal,
        Bold
    };

    enum class Family
    {
        Sans,   // Segoe UI
        Mono    // Consolas
    };

    // A font added with Engine::add_font. 0 = none.
    using FontId = uint8_t;

    struct Style
    {
        float  size = 16;   // pixels
        Weight weight = Weight::Normal;
        Family family = Family::Sans;
        // Set: draws with this font alone (no Segoe/emoji fallback), whatever family says.
        FontId font = 0;
    };

    // Syntax highlighting, one line at a time: fills colors (one packed RGBA8
    // per codepoint of the line, r in the low byte, 0 = no color) given the
    // lexer state at the line's start, and returns the state at its end (e.g.
    // "inside a block comment"). Lines are re-lexed only when they change or
    // the state flowing into them does. Colors apply at render time, so they
    // never enter the document or its undo history; an explicit color span in
    // the document wins over them.
    using Highlighter = std::function<uint32_t(std::u32string_view line, uint32_t state, std::span<uint32_t> colors)>;

    struct Quad
    {
        float4   rect;     // pixels, relative to the layout's top-left
        float4   uv;       // normalized (u0, v0, u1, v1)
        float4   color;    // own color (span paint or syntax), if has_color
        uint32_t atlas;    // index into the engine's atlas textures
        bool     is_color;
        // With its own color the glyph ignores the draw() tint's rgb (a dark
        // editor tint would otherwise multiply syntax colors to black) and
        // keeps only its alpha.
        bool     has_color;
        // Repeating pattern (decorations): uv counts tiles, tile is the atlas
        // rect of one, normalized.
        bool     is_pattern = false;
        float4   tile;
    };

    struct Layout
    {
        std::vector<Quad> quads;
        vec2              size;
    };

    // A clickable span, as a byte range of the UTF-8 text: drawn underlined in
    // the link color, lighter while hovered.
    struct Link
    {
        uint32_t begin = 0;
        uint32_t end = 0;
    };

    struct Caret
    {
        vec2  center;      // horizontal caret position, vertical middle of its line
        float height;
    };

    class Editor;

    // A drop shadow drawn by the glyph shader in the same pass (no second draw): the glyphs'
    // coverage again, moved by offset window pixels and tinted color (straight alpha; the
    // text's own alpha scales it), under the text. Alpha 0 = none. The quads grow to hold
    // it, so it may reach outside the clip rectangle.
    // Not nested in Engine: Clang rejects `= {}` as a default argument there while the class is incomplete.
    struct Shadow
    {
        float4 color  = float4(0, 0, 0, 0);
        vec2   offset = vec2(0, 0);
        // A five-tap blur this many window pixels out (0 = crisp); the quads grow by it too.
        float  blur   = 0.0f;
    };

    class Engine : public Singleton<Engine>
    {
        friend class Singleton<Engine>;
        friend class Editor;

        struct Impl;
        std::unique_ptr<Impl> impl;

        Engine();
        ~Engine();

    public:
        // Once per frame, before any build(): evicts unused atlas items and layouts.
        void begin_frame();

        // Fonts from memory (a FontAsset's file). Each gets a family of its own, picked with
        // Style::font; the engine copies data. Returns 0 when the data is not a font or all
        // ids are taken.
        FontId add_font(std::string_view name, std::string_view data);
        void   remove_font(FontId font);

        // Whether a font added with add_font has a glyph for the codepoint.
        bool   has_glyph(FontId font, char32_t codepoint);

        // The fonts text uses when a Style names none. Every font reaches the engine through a
        // FontAsset; the engine reads no font files itself. Sans is required: text built without
        // it asserts. Emoji runs always take the Emoji font, and have no glyphs without one.
        enum class Role { Sans, Mono, Emoji };

        // Replaces the font of a role. Meant for startup: it drops every cached layout, so call it
        // before any text is built.
        void set_font(Role role, std::string_view name, std::string_view data);

        // Layout-cache queries: request no glyphs, so they are safe to call
        // outside the UI tree walk. Offsets are in codepoints.
        vec2         measure(std::string_view utf8, Style style);
        Caret        caret(std::string_view utf8, Style style, uint32_t offset);
        uint32_t     hit_test(std::string_view utf8, Style style, vec2 at);

        // Lays out utf8, requests its glyphs from the atlas and rasterizes any
        // that are missing (CPU side only). links (sorted, non-overlapping)
        // are drawn as links; hovered_link indexes them, -1 for none.
        void build(std::string_view utf8, Style style, Layout& out,
                   std::span<const Link> links = {}, int hovered_link = -1);

        // Index of the link under at (layout-local pixels, like build()'s
        // quads), or -1.
        int hit_link(std::string_view utf8, Style style, std::span<const Link> links, vec2 at);

        // Built-in vector icon (chevron_right, chevron_down, close, error,
        // warning) fitted and centred in size (pixels), aspect kept. Alpha
        // mask, so it takes the draw() tint like plain text. Same thread rules
        // as build().
        void build_icon(std::string_view name, vec2 size, Layout& out);

        // True when rasterized glyphs are waiting for upload().
        bool has_pending_upload();
        void upload(HAL::CommandList::ptr& list);

        // pos is the layout's top-left in window pixels; quads are clipped to clip.
        // Draws into whatever render target is bound (any blendable format).
        // raw_output writes the sRGB color as is, for off-screen targets such as
        // asset previews; otherwise it goes through ui_output() for the scRGB
        // swapchain, which needs the UI pass's DisplayOutput bound.
        void draw(HAL::CommandList::ptr& list, const Layout& layout, vec2 pos, float4 color, sizer clip, vec2 window_size,
                  bool raw_output = false, const Shadow& shadow = {});
    };

    // A compiler message pinned to the text: drawn as a wavy underline plus an
    // icon at the end of its line.
    struct Diagnostic
    {
        uint32_t    line = 0;     // 0-based
        uint32_t    column = 0;   // 0-based codepoint within the line
        uint32_t    length = 0;   // codepoints; 0 = the word starting at column
        bool        warning = false;
        std::string message;
    };

    // Where an image paragraph (Editor::insert_image) reserved its box, as of
    // the last build: editor space, logical units. The box's width is the
    // widget's to choose (it knows the image's aspect).
    struct ImagePlacement
    {
        uint32_t id;
        vec2     pos;
        float    height;
    };

    // Editable rich text (skb_editor): Unicode input, bidi-aware caret movement,
    // mouse selection with double/triple click, undo/redo. Every call must come
    // from the UI tree-walk thread, like Engine::build. Positions are logical
    // units relative to the editor's top-left; offsets are codepoints.
    class Editor
    {
        struct Impl;
        std::unique_ptr<Impl> impl;

    public:
        enum class Key { Left, Right, Up, Down, Home, End, Backspace, Delete, Enter };

        explicit Editor(Style style);
        ~Editor();

        // Skribidi's input filter callback holds the address of `filter`.
        Editor(const Editor&) = delete;
        Editor& operator=(const Editor&) = delete;

        // Replaces the text and clears undo history. Does not count as a change.
        void        set_text(std::string_view utf8);
        std::string get_text() const;

        // True once after the text changed through editing (typing, paste, undo...).
        bool take_changed();

        void key(Key key, bool shift, bool ctrl);
        void insert(char32_t codepoint);
        void insert(std::string_view utf8);

        // Caret to a 0-based line and codepoint column (clamped), no selection.
        void set_caret(uint32_t line, uint32_t column);

        bool        has_selection() const;
        std::string get_selected_text() const;
        void        delete_selection();
        void        select_all();
        void        select_none();

        void undo();
        void redo();
        bool can_undo() const;
        bool can_redo() const;

        // time_seconds lets the editor detect double and triple clicks.
        void mouse_click(vec2 pos, bool shift, double time_seconds);
        void mouse_drag(vec2 pos);

        // Drag-and-drop of the selection (skb_editor only does drag-to-select).
        bool  selection_contains(vec2 pos) const;
        Caret caret_at(vec2 pos) const;
        // Moves (or copies) the selected text to the caret position under pos,
        // as one undo step, and leaves the dropped text selected.
        void  move_selection(vec2 pos, bool copy);
        // Inserts utf8 (dropped from elsewhere) at the caret position under pos,
        // as one undo step, and leaves it selected.
        void  drop_text(vec2 pos, std::string_view utf8);

        // Codepoints for which this returns false never enter the text, whether
        // typed or pasted.
        std::function<bool(char32_t)> filter;

        // Run over the whole text whenever it changes.
        Highlighter highlighter;

        // Formatting of the selection; with no selection they set what the
        // next typed text gets.
        void toggle_bold();
        void toggle_italic();
        void set_color(float4 color);
        void clear_color();

        // Replaces the current diagnostics. Any text change clears them: their
        // positions would be stale.
        void        set_diagnostics(std::vector<Diagnostic> diagnostics);
        // Message of the diagnostic under pos (as of the last build), or empty.
        std::string diagnostic_at(vec2 pos) const;

        // Block image: a new empty paragraph after the line under pos whose top
        // padding reserves height, marked with id (< 2^31, unique per inserted
        // image). One undo step; the image travels with the text like any
        // paragraph, and deleting the paragraph removes it.
        void insert_image(vec2 pos, uint32_t id, float height);
        std::vector<ImagePlacement> images() const;

        // Glyph quads at scale pixels per logical unit, for the lines overlapping
        // [visible_top, visible_bottom] (editor space) only: lines outside it
        // cost nothing, and their glyphs age out of the atlas. Requests missing
        // glyphs.
        void build(float scale, Layout& out,
                   float visible_top = -std::numeric_limits<float>::max(), float visible_bottom = std::numeric_limits<float>::max());

        // Number of lines (paragraphs).
        uint32_t line_count() const;
        // No text at all; O(1), unlike get_text().
        bool is_empty() const;
        // 1-based numbers of the lines overlapping [visible_top, visible_bottom],
        // in the editor's style, right-aligned to x = right_edge and on their
        // line's baseline (editor space; x may be negative, i.e. left of the
        // text). Drawn with the draw() tint.
        void build_line_numbers(float scale, float right_edge, Layout& out,
                                float visible_top = -std::numeric_limits<float>::max(), float visible_bottom = std::numeric_limits<float>::max());

        // Extent of all paragraphs, logical units.
        vec2 content_size() const;

        Caret              caret() const;
        // (x0, y0, x1, y1) of the selection, limited to the lines overlapping
        // [visible_top, visible_bottom]: a select-all over a large file would
        // otherwise walk every glyph and yield a rect per line, every frame.
        std::vector<float4> selection_rects(float visible_top = -std::numeric_limits<float>::max(),
                                            float visible_bottom = std::numeric_limits<float>::max()) const;
    };
}
