class MS_RaceFinishTrackFixture : MS_RaceTrack
{
	void MS_RaceFinishTrackFixture()
	{
		m_bProximityStandings = true;
		m_aPoints = {vector.Zero, vector.Zero};
		m_aDistances = {0, 0};
		m_aHeights = {0, 0};
		m_aLinePoints = {vector.Zero};
		m_aLineDirections = {vector.Zero};
		m_aLineDistances = {0};
	}

	bool MoveFinish(vector position) { return UpdateFinishPosition(position); }
}

class MS_RaceCheckpointTestSuite
{
	static void Run(MS_CoreTestState state)
	{
		MS_RaceFinishTrackFixture track = new MS_RaceFinishTrackFixture();
		state.Check(track.MoveFinish("10 3 0") && !track.MoveFinish("0.5 20 0")
			&& track.GetLength() == 10 && track.GetLinePoint(0) == "10 0 0" && track.ProjectFinalLeg("10 3 0") == 10,
			"race: invalid moving finish preserves the last valid geometry and proximity score");
		state.Check(track.MoveFinish("0 2 20") && track.GetLength() == 20 && track.ProjectFinalLeg("0 2 20") == 20,
			"race: moving finish resumes at the next valid position");

		RV_ZonePolygon outline = new RV_ZonePolygon();
		array<vector> rectangle = {"-100 0 -100", "100 0 -100", "100 0 100", "-100 0 100"};
		outline.Configure(rectangle);
		RV_ZoneShape boundary;
		string failure;
		bool built = MS_RaceCheckpoint.BuildOuterBoundary(outline, 200, 0, boundary, failure);
		state.Check(built && boundary, "race: builds a closed checkpoint boundary at Outer Bounds");
		if (built && boundary)
		{
			array<vector> course = {"0 0 -80", "0 0 80"};
			array<float> distances = {0, 160};
			MS_RaceCheckpoint full = new MS_RaceCheckpoint();
			MS_RaceCheckpoint clipped = new MS_RaceCheckpoint();
			float fraction;
			state.Check(full.Build(vector.Zero, "1 0 0", course, distances, boundary, failure)
				&& full.CoversBoundary(boundary) && full.Crosses("131 700 -10", "131 700 10", fraction),
				"race: built checkpoint scores the crossing 31 m beyond the inner outline");
			state.Check(clipped.Build(vector.Zero, "1 0 0", course, distances, outline, failure)
				&& !clipped.CoversBoundary(boundary) && !clipped.Crosses("131 700 -10", "131 700 10", fraction),
				"race: clipping to the inner outline fails outer boundary coverage");
			state.Check(!full.Crosses("301 700 -10", "301 700 10", fraction),
				"race: crossing beyond the outer boundary does not count");
		}

		array<vector> narrowNotch = {"0 0 0", "10 0 0", "10 0 10", "7 0 10", "7 0 3", "3 0 3", "3 0 10", "0 0 10"};
		outline.Configure(narrowNotch);
		state.Check(!MS_RaceCheckpoint.BuildOuterBoundary(outline, 3, 0, boundary, failure) && !boundary && !failure.IsEmpty(),
			"race: a folded outer boundary fails with a reason");
	}
}
