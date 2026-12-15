// SPDX-License-Identifier: GPL-2.0-or-later
#include "credential_store.hpp"

namespace blufox::secrets {

void wipe(std::string &s)
{
	volatile char *p = s.empty() ? nullptr : &s[0];
	for (size_t i = 0; i < s.size(); ++i)
		p[i] = 0;
	s.clear();
	s.shrink_to_fit();
}

} // namespace blufox::secrets
