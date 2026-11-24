class TW_IdentityColorProposal
{
	int Packed;
	// Grid order, which breaks score ties.
	int Index;
	vector Oklab;
	float PreferenceSquared;
	// Pack nine memberships into three vectors for native dot products.
	vector GroupsA;
	vector GroupsB;
	vector GroupsC;
	float NearestSquared;
	// Score before crowding: fourth root of NearestSquared * PreferenceSquared.
	float Merit;
	int NearestPacked;
	bool Held;
}

// Candidates close in hue, chroma and lightness. Cell bounds let a pick skip
// members that cannot win or come nearer to the new color; members that are
// visited are scored and updated exactly.
class TW_IdentityColorCell
{
	ref array<TW_IdentityColorProposal> Members = {};
	vector Center;
	float Radius;
	// Component-wise minimum over members: no member is less crowded.
	vector GroupsA;
	vector GroupsB;
	vector GroupsC;
	// Over unheld members.
	float MaxMerit;
	// Squared distance from Center inside which a new held color can come
	// nearer to some unheld member.
	float Reach;
	// Crowding penalty of GroupsA..C when last scored.
	float Penalty;
}

// Weighted Oklab separation with shared crowding across overlapping hue groups.
class TW_IdentityColorGenerator
{
	protected static const float UNSET_DISTANCE_SQUARED = 1000000.0;

	protected ref TW_IdentityColorRandom m_Random;
	protected ref array<ref TW_IdentityColorProposal> m_aHeld = {};
	protected ref array<ref TW_IdentityColorProposal> m_aProposals = {};
	protected ref array<ref TW_IdentityColorCell> m_aCells = {};
	protected ref map<int, int> m_mHeldIndex = new map<int, int>();
	protected ref array<float> m_aGroupHues = {0, 30, 60, 120, 180, 240, 275, 320};
	protected vector m_GroupLoadsA;
	protected vector m_GroupLoadsB;
	protected vector m_GroupLoadsC;
	protected int m_iSeed;
	protected int m_iBuildDurationMs;
	protected int m_iLastRequestDurationMs;
	protected float m_fLastSelectedSeparation;
	protected bool m_bInitialized;
	protected string m_sInitializationError;

	bool Initialize(TW_IdentityColorSettings settings, int seed = 0)
	{
		if (m_bInitialized)
			return false;
		if (!settings || !settings.Validate(m_sInitializationError))
		{
			if (!settings)
				m_sInitializationError = "settings are required";
			return false;
		}

		int started = System.GetTickCount();
		m_iSeed = seed;
		if (m_iSeed == 0)
			m_iSeed = TW_IdentityColorRandom.CreateSessionSeed();
		m_Random = new TW_IdentityColorRandom(m_iSeed);
		BuildCandidates(settings);
		if (m_aProposals.IsEmpty())
		{
			m_sInitializationError = "the configured ranges contain no colors in the candidate grid";
			return false;
		}
		BuildPreferences();
		BuildCells();
		m_bInitialized = true;
		m_sInitializationError = "";
		m_iBuildDurationMs = System.GetTickCount() - started;
		return true;
	}

	Color RequestColor()
	{
		int started = System.GetTickCount();
		int packed;
		bool found = TakeColor(packed);
		m_iLastRequestDurationMs = System.GetTickCount() - started;
		if (!found)
			return null;
		return TW_IdentityColorMath.CreateColor(packed);
	}

	int RequestColors(int count, notnull array<int> packedColors)
	{
		int started = System.GetTickCount();
		int completed;
		int packed;
		while (completed < count && TakeColor(packed))
		{
			packedColors.Insert(packed);
			completed++;
		}
		m_iLastRequestDurationMs = System.GetTickCount() - started;
		return completed;
	}

	int ReleaseColors(notnull array<int> packedColors)
	{
		int released;
		foreach (int packed : packedColors)
		{
			int index;
			if (!m_mHeldIndex.Find(packed, index))
				continue;
			m_aHeld[index].Held = false;
			int last = m_aHeld.Count() - 1;
			m_mHeldIndex.Remove(packed);
			if (index != last)
			{
				m_aHeld[index] = m_aHeld[last];
				m_mHeldIndex.Set(m_aHeld[index].Packed, index);
			}
			m_aHeld.Remove(last);
			released++;
		}
		if (released > 0)
		{
			// Re-sum after releases so subtraction error cannot accumulate.
			m_GroupLoadsA = vector.Zero;
			m_GroupLoadsB = vector.Zero;
			m_GroupLoadsC = vector.Zero;
			foreach (TW_IdentityColorProposal retained : m_aHeld)
			{
				m_GroupLoadsA = m_GroupLoadsA + retained.GroupsA;
				m_GroupLoadsB = m_GroupLoadsB + retained.GroupsB;
				m_GroupLoadsC = m_GroupLoadsC + retained.GroupsC;
			}
			foreach (TW_IdentityColorProposal proposal : m_aProposals)
			{
				if (proposal.Held || m_mHeldIndex.Contains(proposal.NearestPacked))
					continue;
				proposal.NearestSquared = UNSET_DISTANCE_SQUARED;
				proposal.NearestPacked = 0;
			}
			// Crowding fell, so stored cell penalties no longer bound it. Every
			// cell is revisited because reset members can sit anywhere.
			foreach (TW_IdentityColorCell cell : m_aCells)
			{
				cell.Penalty = 1;
				cell.Reach = UNSET_DISTANCE_SQUARED;
			}
			foreach (TW_IdentityColorProposal held : m_aHeld)
				IncludeHeldColor(held);
		}
		return released;
	}

	protected bool TakeColor(out int packed)
	{
		if (!m_bInitialized || m_aHeld.Count() == m_aProposals.Count())
			return false;
		int selected = ChooseProposal();
		TW_IdentityColorProposal chosen = m_aProposals[selected];
		packed = chosen.Packed;
		m_fLastSelectedSeparation = 0;
		if (!m_aHeld.IsEmpty())
			m_fLastSelectedSeparation = 100.0 * Math.Sqrt(chosen.NearestSquared);
		chosen.Held = true;
		m_GroupLoadsA = m_GroupLoadsA + chosen.GroupsA;
		m_GroupLoadsB = m_GroupLoadsB + chosen.GroupsB;
		m_GroupLoadsC = m_GroupLoadsC + chosen.GroupsC;
		// A released color must rebuild its distance to the remaining held set.
		chosen.NearestSquared = 0;
		chosen.NearestPacked = packed;
		m_mHeldIndex.Set(packed, m_aHeld.Count());
		m_aHeld.Insert(chosen);
		IncludeHeldColor(chosen);
		return true;
	}

	protected int ChooseProposal()
	{
		if (m_aHeld.IsEmpty())
			return m_Random.NextBelow(m_aProposals.Count());
		// Half shares for teal/violet; quarter share for pink.
		vector loadsB = m_GroupLoadsB;
		loadsB[1] = loadsB[1] * 2;
		vector loadsC = m_GroupLoadsC;
		loadsC[0] = loadsC[0] * 2;
		loadsC[1] = loadsC[1] * 4;
		// Crowding only rises between releases, so a cell's stored penalty still
		// bounds its members. Score the most promising cell first, then only
		// cells that can still win.
		TW_IdentityColorCell first;
		float firstBound = -1;
		foreach (TW_IdentityColorCell cell : m_aCells)
		{
			float bound = cell.MaxMerit / cell.Penalty;
			if (bound > firstBound)
			{
				first = cell;
				firstBound = bound;
			}
		}
		int best = -1;
		float bestScore = -1;
		ScoreCell(first, loadsB, loadsC, best, bestScore);
		foreach (TW_IdentityColorCell other : m_aCells)
		{
			if (other != first && other.MaxMerit / other.Penalty >= bestScore)
				ScoreCell(other, loadsB, loadsC, best, bestScore);
		}
		return best;
	}

	protected void ScoreCell(TW_IdentityColorCell cell, vector loadsB, vector loadsC, inout int best, inout float bestScore)
	{
		float cellPenalty = CrowdingPenalty(cell.GroupsA, cell.GroupsB, cell.GroupsC, loadsB, loadsC);
		cell.Penalty = cellPenalty;
		if (cell.MaxMerit / cellPenalty < bestScore)
			return;
		foreach (TW_IdentityColorProposal proposal : cell.Members)
		{
			if (proposal.Held || proposal.Merit / cellPenalty < bestScore)
				continue;
			// Fourth root of distance^2 * preference^2 / (1 + crowd)^16:
			// same ranking, without underflow when a group becomes empty.
			float score = proposal.Merit / CrowdingPenalty(proposal.GroupsA, proposal.GroupsB, proposal.GroupsC, loadsB, loadsC);
			if (score > bestScore || (score == bestScore && proposal.Index < best))
			{
				best = proposal.Index;
				bestScore = score;
			}
		}
	}

	protected float CrowdingPenalty(vector groupsA, vector groupsB, vector groupsC, vector loadsB, vector loadsC)
	{
		float crowd = vector.Dot(groupsA, m_GroupLoadsA)
			+ vector.Dot(groupsB, loadsB)
			+ vector.Dot(groupsC, loadsC);
		float penalty = 1 + crowd;
		penalty = penalty * penalty;
		return penalty * penalty;
	}

	protected void IncludeHeldColor(TW_IdentityColorProposal held)
	{
		vector oklab = held.Oklab;
		foreach (TW_IdentityColorCell cell : m_aCells)
		{
			if (vector.DistanceSq(cell.Center, oklab) <= cell.Reach)
				UpdateCell(cell, held);
		}
	}

	// Includes a new held color in members' nearest distances, then recomputes
	// the cell's bounds over its unheld members.
	protected void UpdateCell(TW_IdentityColorCell cell, TW_IdentityColorProposal held)
	{
		vector oklab = held.Oklab;
		int packed = held.Packed;
		float maxNearestSquared = -1;
		float maxMerit = -1;
		foreach (TW_IdentityColorProposal proposal : cell.Members)
		{
			if (proposal.Held)
				continue;
			float distanceSquared = vector.DistanceSq(proposal.Oklab, oklab);
			if (distanceSquared < proposal.NearestSquared)
			{
				proposal.NearestSquared = distanceSquared;
				proposal.NearestPacked = packed;
				proposal.Merit = Math.Sqrt(Math.Sqrt(distanceSquared * proposal.PreferenceSquared));
			}
			if (proposal.NearestSquared > maxNearestSquared)
				maxNearestSquared = proposal.NearestSquared;
			if (proposal.Merit > maxMerit)
				maxMerit = proposal.Merit;
		}
		cell.MaxMerit = maxMerit;
		cell.Reach = -1;
		if (maxNearestSquared >= 0)
		{
			float reach = Math.Sqrt(maxNearestSquared) + cell.Radius;
			cell.Reach = reach * reach;
		}
	}

	protected void BuildCandidates(TW_IdentityColorSettings settings)
	{
		map<int, bool> seen = new map<int, bool>();
		int packed;
		// L 0..1, a/b -0.4..0.4, all in 0.01 steps.
		for (int l = 0; l <= 100; l++)
		for (int a = -40; a <= 40; a++)
		for (int b = -40; b <= 40; b++)
		{
			if (TW_IdentityColorMath.OklabToPackedColor(l / 100.0, a / 100.0, b / 100.0, packed))
				OfferColor(packed, settings, seen);
		}
		// Include exact cube corners even when the grid misses a gamut boundary.
		OfferColor(Pack(0, 0, 0), settings, seen);
		OfferColor(Pack(255, 255, 255), settings, seen);
		OfferColor(Pack(255, 0, 0), settings, seen);
		OfferColor(Pack(0, 255, 0), settings, seen);
		OfferColor(Pack(0, 0, 255), settings, seen);
		OfferColor(Pack(255, 255, 0), settings, seen);
		OfferColor(Pack(0, 255, 255), settings, seen);
		OfferColor(Pack(255, 0, 255), settings, seen);
	}

	protected void OfferColor(int packed, TW_IdentityColorSettings settings, map<int, bool> seen)
	{
		if (seen.Contains(packed))
			return;
		int red, green, blue;
		TW_IdentityColorMath.UnpackSrgbBytes(packed, red, green, blue);
		int maximum = Math.Max(red, Math.Max(green, blue));
		int minimum = Math.Min(red, Math.Min(green, blue));
		float brightness = maximum / 255.0;
		if (brightness < settings.BrightnessMinimum || brightness > settings.BrightnessMaximum)
			return;
		float saturation;
		if (maximum > 0)
			saturation = (maximum - minimum) / (float)maximum;
		if (saturation < settings.SaturationMinimum || saturation > settings.SaturationMaximum)
			return;
		TW_IdentityColorProposal proposal = new TW_IdentityColorProposal();
		proposal.Packed = packed;
		proposal.Index = m_aProposals.Count();
		proposal.Oklab = TW_IdentityColorMath.PackedColorToOklab(packed);
		BuildGroupMemberships(proposal, red, green, blue);
		proposal.NearestSquared = UNSET_DISTANCE_SQUARED;
		m_aProposals.Insert(proposal);
		seen.Set(packed, true);
	}

	protected void BuildPreferences()
	{
		array<float> caps = {};
		caps.Resize(36);
		foreach (TW_IdentityColorProposal proposal : m_aProposals)
		{
			float chroma = Math.Sqrt(proposal.Oklab[1] * proposal.Oklab[1] + proposal.Oklab[2] * proposal.Oklab[2]);
			int bin = Math.Floor(HueBin(proposal));
			caps[bin] = Math.Max(caps[bin], chroma);
		}
		array<float> smooth = {};
		for (int i = 0; i < 36; i++)
			smooth.Insert(Math.Max(caps[i], Math.Max(caps[(i + 35) % 36], caps[(i + 1) % 36])));
		foreach (TW_IdentityColorProposal candidate : m_aProposals)
		{
			float c = Math.Sqrt(candidate.Oklab[1] * candidate.Oklab[1] + candidate.Oklab[2] * candidate.Oklab[2]);
			float hue = HueBin(candidate);
			int index = Math.Floor(hue);
			float t = hue - index;
			float cap = smooth[index] * (1 - t) + smooth[(index + 1) % 36] * t;
			float relative = 0;
			if (cap > 0.000001)
				relative = Math.Min(1, c / cap);
			float preference = 0.75 + 0.25 * relative;
			candidate.PreferenceSquared = preference * preference;
		}
	}

	// Cells span 3 degrees of the HSV hue that group memberships use, 0.1
	// lightness and 0.04 chroma, with 0.01 chroma steps below 0.04 where group
	// strength fades to neutral. Cells only decide what a pick may skip, so
	// their sizes trade bound tightness against per-cell work.
	protected void BuildCells()
	{
		map<int, TW_IdentityColorCell> cells = new map<int, TW_IdentityColorCell>();
		foreach (TW_IdentityColorProposal proposal : m_aProposals)
		{
			int red, green, blue;
			TW_IdentityColorMath.UnpackSrgbBytes(proposal.Packed, red, green, blue);
			int hueBand = Math.Floor(SrgbHue(red, green, blue) / 3);
			float chroma = Math.Sqrt(proposal.Oklab[1] * proposal.Oklab[1] + proposal.Oklab[2] * proposal.Oklab[2]);
			int chromaBand = Math.Floor(chroma / 0.01);
			if (chromaBand > 3)
				chromaBand = 3 + Math.Floor(chroma / 0.04);
			int lightnessBand = Math.Floor(proposal.Oklab[0] * 10);
			int key = (hueBand * 16 + chromaBand) * 16 + lightnessBand;
			TW_IdentityColorCell cell;
			if (!cells.Find(key, cell))
			{
				cell = new TW_IdentityColorCell();
				cell.GroupsA = proposal.GroupsA;
				cell.GroupsB = proposal.GroupsB;
				cell.GroupsC = proposal.GroupsC;
				cell.Penalty = 1;
				cell.Reach = UNSET_DISTANCE_SQUARED;
				cells.Insert(key, cell);
				m_aCells.Insert(cell);
			}
			cell.Members.Insert(proposal);
			cell.GroupsA = MinimumComponents(cell.GroupsA, proposal.GroupsA);
			cell.GroupsB = MinimumComponents(cell.GroupsB, proposal.GroupsB);
			cell.GroupsC = MinimumComponents(cell.GroupsC, proposal.GroupsC);
		}
		foreach (TW_IdentityColorCell built : m_aCells)
		{
			vector sum = vector.Zero;
			foreach (TW_IdentityColorProposal member : built.Members)
				sum = sum + member.Oklab;
			built.Center = sum * (1.0 / built.Members.Count());
			foreach (TW_IdentityColorProposal placed : built.Members)
				built.Radius = Math.Max(built.Radius, vector.Distance(built.Center, placed.Oklab));
			// Padding keeps float rounding from culling a member that would change.
			built.Radius = built.Radius + 0.001;
		}
	}

	protected static vector MinimumComponents(vector a, vector b)
	{
		return Vector(Math.Min(a[0], b[0]), Math.Min(a[1], b[1]), Math.Min(a[2], b[2]));
	}

	protected void BuildGroupMemberships(TW_IdentityColorProposal proposal, int red, int green, int blue)
	{
		float hue = SrgbHue(red, green, blue);
		vector groupsA, groupsB, groupsC;
		float total;
		for (int group = 0; group < 8; group++)
		{
			float membership = Math.Pow(2.718281828, 8 * (Math.Cos((hue - m_aGroupHues[group]) * Math.PI / 180) - 1));
			total = total + membership;
			if (group < 3) groupsA[group] = membership;
			else if (group < 6) groupsB[group - 3] = membership;
			else groupsC[group - 6] = membership;
		}
		float strength = Math.Min(1, Math.Sqrt(proposal.Oklab[1] * proposal.Oklab[1] + proposal.Oklab[2] * proposal.Oklab[2]) / 0.04);
		float scale = strength / total;
		proposal.GroupsA = groupsA * scale;
		proposal.GroupsB = groupsB * scale;
		groupsC = groupsC * scale;
		groupsC[2] = 1 - strength;
		proposal.GroupsC = groupsC;
	}

	// HSV hue in degrees; zero for greys.
	protected static float SrgbHue(int red, int green, int blue)
	{
		int maximum = Math.Max(red, Math.Max(green, blue));
		int delta = maximum - Math.Min(red, Math.Min(green, blue));
		float hue;
		if (delta > 0)
		{
			if (maximum == red) hue = 60.0 * (green - blue) / delta;
			else if (maximum == green) hue = 60.0 * (blue - red) / delta + 120;
			else hue = 60.0 * (red - green) / delta + 240;
			if (hue < 0) hue = hue + 360;
		}
		return hue;
	}

	protected static float HueBin(TW_IdentityColorProposal proposal)
	{
		float turns = Math.Atan2(proposal.Oklab[2], proposal.Oklab[1]) / (2 * Math.PI) + 1;
		return (turns - Math.Floor(turns)) * 36;
	}

	protected static int Pack(int red, int green, int blue)
	{
		return (255 << 24) | (red << 16) | (green << 8) | blue;
	}

	bool IsInitialized() { return m_bInitialized; }
	string GetInitializationError() { return m_sInitializationError; }
	int GetSeed() { return m_iSeed; }
	int GetUniqueCandidateCount() { return m_aProposals.Count(); }
	int GetRemainingCandidateCount() { return m_aProposals.Count() - m_aHeld.Count(); }
	int GetIssuedColorCount() { return m_aHeld.Count(); }
	int GetBuildDurationMs() { return m_iBuildDurationMs; }
	int GetLastRequestDurationMs() { return m_iLastRequestDurationMs; }
	float GetLastSelectedSeparation() { return m_fLastSelectedSeparation; }
	bool TestOnly_HasIssuedColor(int packed) { return m_mHeldIndex.Contains(packed); }
}
