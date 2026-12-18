#pragma once

#include <cstdint>

class Startup {
public:
	enum Step : unsigned { Launched = 1, Limits = 2, Previous = 4 };
	using Attempt = std::uint64_t;

	void begin()
	{
		++attempt;
		pending = Launched | Limits | Previous;
	}

	// True when the step was still pending.
	bool finish(Step step)
	{
		if (!(pending & step))
			return false;
		pending &= ~step;
		return true;
	}

	bool done(unsigned steps) const { return !(pending & steps); }

	Attempt attempt = 0;

private:
	unsigned pending = 0;
};
