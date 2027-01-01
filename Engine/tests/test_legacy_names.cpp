// Code written before the rename includes krom.h and uses Krom::. This file
// keeps the old spelling on purpose: it must compile next to the new names.
#include "krom.h"
#if defined(KROM_WITH_2D)
#include "krom2d.h"
#endif
#include "nyx.h"

#include <type_traits>

static_assert(std::is_same_v<Krom::GraphicsConfig, Nyx::GraphicsConfig>);
static_assert(std::is_same_v<Krom::Key, Nyx::Key>);
static_assert(std::is_same_v<decltype(&Krom::Quit), decltype(&Nyx::Quit)>);
#if defined(KROM_WITH_2D)
static_assert(Krom::STRETCH_FIT == Nyx::STRETCH_FIT);
#endif

namespace {
using namespace Krom;
[[maybe_unused]] constexpr int kUnqualified = MaterialModel::PBR;
}
