#pragma once

#include <functional>

// Called with a percentage while something runs in the background. It can throw to cancel the work.
using Progress = std::function<void(int percent)>;
