// Small pieces of game GUI XML shared by the loader's generated items (Esc-menu buttons, trooper-wheel buttons).
// No game names: the tests build them.
#pragma once

#include <string>

#include "gui/nativemods/NativeModsScreenXml.h" // screenxml::Escape

namespace guixml {

constexpr const char* kTex = "data/textures/gui/";

inline bool HasText(const char* s)
{
    return s && s[0];
}

// A flat square in the game's square.tga, tinted (color: rrggbb or rrggbbaa).
inline std::string Square(int size, const char* color, const char* extra = "")
{
    return std::string("<RenderObject2D texture=\"") + kTex + "square.tga\" sizeX=\"" + std::to_string(size) +
           "\" sizeY=\"" + std::to_string(size) + "\" color=\"" + color + "\"" + extra + "/>";
}

// A plugin's texture drawn size x size. blendMode: "" keeps the texture's alpha.
inline std::string Icon(const std::string& texture, int size, const char* blendMode, const char* extra = "")
{
    std::string blend = blendMode[0] ? std::string(" blendMode=\"") + blendMode + "\"" : std::string();
    return "<RenderObject2D texture=\"" + screenxml::Escape(texture) + "\" sizeX=\"" + std::to_string(size) +
           "\" sizeY=\"" + std::to_string(size) + "\"" + blend + extra + "/>";
}

// A short centered text that shrinks to fit width.
inline std::string Label(const std::string& text, int width, const char* color)
{
    return "<ButtonText align=\"c\" text=\"" + screenxml::Escape(text) + "\" font=\"header_4\" sizeX=\"" +
           std::to_string(width) + "\" fontAutoDownsize=\"true\" textColor=\"" + color + "\"/>";
}

} // namespace guixml
