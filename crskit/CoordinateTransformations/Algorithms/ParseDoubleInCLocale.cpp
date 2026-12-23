#include "pch.h"
#include "ParseDoubleInCLocale.h"

#include <cerrno>
#include <clocale>
#include <cstdlib>

#ifdef __APPLE__
#include <xlocale.h>
#endif

namespace CrsKit::CoordinateTransformations::Algorithms
{
	auto ParseDoubleInCLocale(std::string const& text, double& value) -> bool
	{
		if (text.empty())
			return false;

		char* end{};
		errno = 0;
#ifdef _WIN32
		static auto const cLocale = _create_locale(LC_NUMERIC, "C");
		value = _strtod_l(text.c_str(), &end, cLocale);
#else
		static auto const cLocale = newlocale(LC_ALL_MASK, "C", locale_t{});
		value = strtod_l(text.c_str(), &end, cLocale);
#endif
		return end == text.c_str() + text.size() && ERANGE != errno;
	}
}
