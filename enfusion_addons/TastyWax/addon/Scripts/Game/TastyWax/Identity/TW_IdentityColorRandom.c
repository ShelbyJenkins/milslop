// Minimal-standard Lehmer generator advanced with Schrage's method, so every
// intermediate value stays inside a signed 32-bit integer.
class TW_IdentityColorRandom
{
	static const int MODULUS = 2147483647;
	static const int MULTIPLIER = 16807;
	static const int QUOTIENT = 127773;
	static const int REMAINDER = 2836;
	static const int SEED_LIMIT = 1000000;

	protected int m_iState;

	void TW_IdentityColorRandom(int seed)
	{
		int normalized = seed;
		if (normalized < 0)
			normalized = -normalized;
		if (normalized <= 0 || normalized >= MODULUS)
			normalized = 1;

		m_iState = normalized;
	}

	// Returns a value in [1, MODULUS).
	int NextInt()
	{
		int high = m_iState / QUOTIENT;
		int low = m_iState % QUOTIENT;
		int next = MULTIPLIER * low - REMAINDER * high;
		if (next <= 0)
			next += MODULUS;

		m_iState = next;
		return next;
	}

	// Rejection sampling avoids modulo bias in [0, bound).
	int NextBelow(int bound)
	{
		if (bound <= 1)
			return 0;

		int range = MODULUS - 1;
		int limit = range - range % bound;
		int value = NextInt() - 1;
		while (value >= limit)
			value = NextInt() - 1;
		return value % bound;
	}

	// Session entropy for production construction. Wall clock and process
	// uptime are mixed with a bounded engine draw, because Enfusion's
	// large-range Math.RandomInt path can wrap to zero near the signed limit.
	static int CreateSessionSeed()
	{
		int seed = PositiveSeedFragment(System.GetUnixTime());
		seed += PositiveSeedFragment(System.GetTickCount());

		int engineFragment = Math.RandomInt(1, SEED_LIMIT);
		if (engineFragment > 0)
			seed += engineFragment;
		else
			seed++;

		if (seed <= 0 || seed >= MODULUS)
			return 1;

		return seed;
	}

	protected static int PositiveSeedFragment(int value)
	{
		int fragment = value % SEED_LIMIT;
		if (fragment < 0)
			fragment = -fragment;

		return fragment;
	}
}
