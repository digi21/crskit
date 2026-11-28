#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "TokenWkt.h"

namespace CrsKit::Wkt
{
	class WktDeserializer
	{
		std::unique_ptr<TokenWkt> root;

	public:
		// Maximum accepted square-bracket nesting depth, in levels.
		static constexpr std::size_t MaximumDepth{ 64 };

		// Throws WktParseException when the text is malformed or nests more than MaximumDepth levels.
		explicit WktDeserializer(std::string const& wktString) noexcept(false);

		auto GetRootNode() const -> const TokenWkt&;

	private:
		// node: observer to the current parent (ownership lives in the parent / in 'root').
		// depth: number of enclosing '[' of node.
		auto RellenaArbol(TokenWkt* node, size_t& i, size_t& j, char* text, size_t depth) -> void;
	};
}
