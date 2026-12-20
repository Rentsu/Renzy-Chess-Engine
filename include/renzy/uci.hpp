#ifndef RENZY_UCI_HPP
#define RENZY_UCI_HPP

#include <iosfwd>

namespace renzy::chess {

int run_uci(std::istream& input, std::ostream& output);

} // namespace renzy::chess

#endif
