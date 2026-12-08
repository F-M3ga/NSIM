#pragma once

#include "Snapshot.h"

// Game thread only: copies everything NSIM needs about one actor into a Snapshot (plain data).
namespace NSIM::Collect
{
	Snapshot Capture(RE::Actor* a_actor);
}
