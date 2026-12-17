#pragma once

#include <algorithm>
#include <charconv>
#include <expected>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace star::editor {

struct DockLayout {
    enum class Kind { Tabs, Row, Column };
    Kind kind = Kind::Tabs;
    int percent = 50;
    std::vector<DockLayout> children;
    std::vector<std::string> panels;

    bool contains(std::string_view id) const {
        return std::ranges::find(panels, id) != panels.end() ||
               std::ranges::any_of(children, [id](const auto &child) { return child.contains(id); });
    }
};

// A split has exactly two children. A leaf contains one or more tab references.
class LayoutParser {
  public:
    explicit LayoutParser(std::string_view source) : m_input(source) {}

    std::expected<DockLayout, std::string> parse() {
        if (m_input.size() > 65536)
            return std::unexpected("Layout exceeds 64 KiB");
        consume("\xEF\xBB\xBF");
        DockLayout root;
        const bool parsed = readNode(root, 0);
        skipWhitespace();
        if (!parsed || !m_input.empty()) {
            return std::unexpected("Invalid layout near: " + std::string(m_input.substr(0, 48)));
        }
        return root;
    }

  private:
    std::string_view m_input;
    std::set<std::string> m_used;

    void skipWhitespace() {
        while (!m_input.empty() && std::string_view(" \r\n\t").contains(m_input.front()))
            m_input.remove_prefix(1);
    }

    bool consume(std::string_view token) {
        skipWhitespace();
        if (!m_input.starts_with(token))
            return false;
        m_input.remove_prefix(token.size());
        return true;
    }

    bool readNode(DockLayout &node, int depth) {
        if (depth > 12)
            return false;
        if (consume("<tabs>")) {
            while (consume("<panel ")) {
                if (!consume("id=\""))
                    return false;
                const auto end = m_input.find('"');
                if (end == 0 || end > 80)
                    return false;
                auto &id = node.panels.emplace_back(m_input.substr(0, end));
                if (!m_used.insert(id).second || m_used.size() > 128)
                    return false;
                m_input.remove_prefix(end + 1);
                if (!consume("/>"))
                    return false;
            }
            return !node.panels.empty() && consume("</tabs>");
        }
        const bool row = consume("<row ");
        if (!row && !consume("<column "))
            return false;
        node.kind = row ? DockLayout::Kind::Row : DockLayout::Kind::Column;
        if (!consume("first=\""))
            return false;
        const auto [end, error] = std::from_chars(m_input.data(), m_input.data() + m_input.size(), node.percent);
        if (error != std::errc{} || node.percent < 10 || node.percent > 90)
            return false;
        m_input.remove_prefix(static_cast<std::size_t>(end - m_input.data()));
        if (!consume("\"") || !consume(">"))
            return false;
        node.children.resize(2);
        return readNode(node.children[0], depth + 1) && readNode(node.children[1], depth + 1) &&
               consume(row ? "</row>" : "</column>");
    }
};

inline constexpr std::string_view studioLayout = R"(
<row first="76">
    <column first="69">
        <tabs><panel id="Scene"/></tabs>
        <tabs><panel id="Content"/><panel id="Console"/><panel id="Statistics"/></tabs>
    </column>
    <column first="36">
        <tabs><panel id="Hierarchy"/></tabs>
        <tabs><panel id="Inspector"/></tabs>
    </column>
</row>)";

inline constexpr std::string_view reviewLayout = R"(
<column first="68">
    <row first="22">
        <tabs><panel id="Hierarchy"/><panel id="Content"/></tabs>
        <tabs><panel id="Scene"/></tabs>
    </row>
    <row first="63">
        <tabs><panel id="Console"/><panel id="Statistics"/></tabs>
        <tabs><panel id="Inspector"/></tabs>
    </row>
</column>)";

} // namespace star::editor
