#include "theme.hpp"
namespace m3 {
Theme& theme() { static Theme t; return t; }
}
