class MS_TeamPopulationPolicy
{
	// Authoring hygiene: per-entry team ratios must describe the whole pool.
	// The runtime split normalizes anyway, so only genuinely wrong sums fail.
	static const float RATIO_SUM_EPSILON = 0.005;

	static bool DeriveHardLimits(
		notnull array<float> ratios,
		int maximumPlayers,
		notnull array<int> hardLimits,
		out string rejectionReason)
	{
		hardLimits.Clear();
		rejectionReason = "";
		if (maximumPlayers < 1 || maximumPlayers > 128)
		{
			rejectionReason = string.Format(
				"host maximum is out of range:%1",
				maximumPlayers
			);
			return false;
		}
		if (ratios.IsEmpty())
		{
			rejectionReason = "team ratios are missing";
			return false;
		}

		float ratioSum;
		foreach (float ratio : ratios)
		{
			if (ratio <= 0)
			{
				rejectionReason = "every team ratio must be positive";
				return false;
			}
			ratioSum += ratio;
		}
		if (Math.AbsFloat(ratioSum - 1.0) > RATIO_SUM_EPSILON)
		{
			rejectionReason = string.Format(
				"team ratios must sum to 1:%1",
				ratioSum
			);
			return false;
		}

		array<float> remainders = {};
		int allocatedSeats;
		foreach (float shareRatio : ratios)
		{
			float idealSeats = (maximumPlayers * shareRatio) / ratioSum;
			int floorSeats = Math.Floor(idealSeats);
			hardLimits.Insert(floorSeats);
			remainders.Insert(idealSeats - floorSeats);
			allocatedSeats += floorSeats;
		}
		int leftoverSeats = maximumPlayers - allocatedSeats;
		while (leftoverSeats > 0)
		{
			int bestIndex = -1;
			float bestRemainder = -1;
			foreach (int remainderIndex, float remainder : remainders)
			{
				if (remainder > bestRemainder)
				{
					bestRemainder = remainder;
					bestIndex = remainderIndex;
				}
			}
			if (bestIndex < 0)
				break;
			hardLimits[bestIndex] = hardLimits[bestIndex] + 1;
			remainders[bestIndex] = -1;
			leftoverSeats--;
		}

		foreach (int seatIndex, int seats : hardLimits)
		{
			if (seats < 1)
			{
				rejectionReason = string.Format(
					"team ratio yields zero seats:%1",
					seatIndex
				);
				return false;
			}
		}
		return true;
	}
}
