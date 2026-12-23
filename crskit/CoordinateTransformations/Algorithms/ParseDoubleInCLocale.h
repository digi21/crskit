#pragma once

#include <string>

namespace CrsKit::CoordinateTransformations::Algorithms
{
	// Parses the whole of `text` as a double in the C locale, whatever the locale of the host application.
	// False if `text` is empty, is not consumed entirely or is out of the range of double.
	// std::from_chars is not used: Apple's libc++ provides it for floating point only from macOS 26.0.
	[[nodiscard]] auto ParseDoubleInCLocale(std::string const& text, double& value) -> bool;
}
