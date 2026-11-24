[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Runs the sea or driving trials on every ship carrying CBM_TrialProbeComponent and writes their samples.")]
class CBM_TrialsComponentClass : ScriptComponentClass
{
}

enum CBM_ETrialProgramme
{
	SEA,
	DRIVING
}

enum CBM_ETrialStep
{
	WAIT_SHIPS,
	SEABED_SURVEY,
	SURVEY,
	CALM,
	SETTLE,
	HEAVE,
	ROLL,
	PITCH,
	LOAD_CENTRE,
	LOAD_EDGE,
	UNLOAD,
	SEA_SETTLE,
	SEA,
	MANOEUVRE
}

//! Server-side trials for floating ships. Every ship carrying CBM_TrialProbeComponent receives
//! each stimulus at the same moment.
//!
//! Every sea the trials run in is a Nobody's Sea template: the world carries an
//! NS_SeaState_Independent controller, named by m_sSeaControllerName, and at each change the
//! trials ask it for a WMO sea-state code, applied at once. The trials never write the ocean
//! material themselves; the controller restores it when the world ends.
//!
//! The sea trials release the ships from a heave offset, a roll and a pitch in the calm sea,
//! load the deck on the centre line and at the deck edge, then run blocks in the sea as
//! authored and in each storm, each after the sea build time.
//!
//! -cbmSeas "<codes>" replaces the sea blocks with one per code, in order, the sea as authored
//! measured only where listed; -cbmSeas none runs no sea block. -cbmCalmBlock 0 leaves out the
//! calm block, the settle, releases, loads and deck cargo in the calm sea: the ships are placed
//! when the first or driving sea is asked for and settle while it builds, and each driven ship then
//! starts its manoeuvre where it floats. -cbmAheadAtSpeed 1 starts the ahead manoeuvre at the
//! trial speed and -cbmAheadSeconds <seconds> sets its length alone. Run-CBM_Trials.ps1 -Step
//! passes these for a tuning step, so a run measures only what that step's test reads.
//!
//! The driving trials set any deck cargo down, then every ship runs its own manoeuvre from home
//! in the calm sea, all at once: from rest full ahead, full astern, or full rudder with the
//! throttle closed; from the trial speed a coast with the throttle closed, a crash stop at full
//! astern, or a turn at full ahead and full rudder; and from rest again a turn at full astern and
//! full rudder, backing along its home heading. Each ship stops at its manoeuvre's length; the
//! trials end with the longest. A driving sea state other than the calm one, -cbmDrivingSea <code>,
//! is asked for after the settle instead; the manoeuvres start in it, as sea 1, after the build time.
//!
//! -cbmHandling <setting> sets the helm handling of every ship but the watch-only ones.
//!
//! -cbmSolo <manoeuvres> keeps only the ships running those manoeuvres, by name such as AHEAD or
//! TURN,ASTERN_TURN, and deletes every other ship before the survey, so one boat meets the sea with no other hull
//! querying it: the installed engine's ocean sampler has contradicted itself with eight boats
//! afloat and not with one.
//!
//! -cbmCourse "<x> <z> <heading>" moves the home of the ships -cbmSolo keeps to another course:
//! the first to world x and z, the others by the same offset, so a second ship on the ocean's
//! lattice lane still meets the same sea, all on the heading in degrees. It needs -cbmSolo; it
//! lets a boat drive across or along the waves where the authored home only meets them head on.
//!
//! -cbmReleaseAfter <seconds> hands each ship running full ahead back to its native controller
//! that many seconds into its manoeuvre, with the throttle closed and the forward gear kept, as a
//! captain lets go of the throttle under way, and samples it to the manoeuvre's end.
//!
//! -cbmLockSearch <degrees> makes the first ship turning ahead walk its outboards' lock down from
//! that a degree at a time to the most that holds the turn: a turn holds once the ship has kept
//! headway for LOCK_TEST_SECONDS without still slowing at their end. A turn that loses headway
//! fails, and the engine runs down to idle before the ship goes home to try a degree less.
//!
//! -cbmSurvey <spacing> surveys the terrain instead of the world's programme: the surface height
//! every spacing metres over its bounds, the seabed under the sea, for placing driving ships.
//!
//! Log lines start with CBM_TRIALS; samples go to $profile:CatalinaBoatMixer/<run>/samples.csv,
//! deck cargo rows to cargo.csv beside it and the survey to seabed.csv.
class CBM_TrialsComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.ComboBox, "Trials this world runs: the sea trials, or the driving trials in calm water.", enums: ParamEnumArray.FromEnum(CBM_ETrialProgramme))]
	protected CBM_ETrialProgramme m_eProgramme;

	[Attribute("CBM_Sea", UIWidgets.EditBox, "Name of the world entity carrying Nobody's Sea's NS_SeaStateComponent, the controller every sea of the trials is asked of.")]
	protected string m_sSeaControllerName;

	[Attribute("0", UIWidgets.EditBox, "WMO sea-state code of the controller's template the release, load and settle stages run in: 0, the calm sea, which the dedicated server flattens completely.")]
	protected int m_iCalmSeaState;

	[Attribute("2", UIWidgets.EditBox, "Sea-state code of the block in the sea as authored: state 2, the Nobody's Sea template nearest Everon's own sea, OceanWindSpeed 8.5 against Everon's 7.687.")]
	protected int m_iAuthoredSeaState;

	[Attribute("4 5 6", UIWidgets.EditBox, "Sea-state codes of the storm blocks after the authored sea, separated by spaces. -cbmSeas replaces the authored sea and these.")]
	protected string m_sStormSeaStates;

	[Attribute("0", UIWidgets.EditBox, "Sea-state code the driving manoeuvres run in. At the calm code they run in the calm sea; otherwise the controller is asked for it after the settle and the sea gets the build time before the manoeuvres start. -cbmDrivingSea overrides it.")]
	protected int m_iDrivingSeaState;

	[Attribute("", UIWidgets.EditBox, "Name of the one manoeuvre whose ship the driving trials keep, such as AHEAD: every other ship, watch-only ones included, is deleted before the survey, so one boat meets the sea alone. Empty keeps every ship. -cbmSolo overrides it.")]
	protected string m_sSoloManoeuvre;

	//! Seconds into the ahead manoeuvre at which -cbmReleaseAfter closes the throttle; 0 never does.
	protected float m_fReleaseAfterSeconds;
	//! The lock -cbmLockSearch starts from, degrees, or -1 for none; the ship it walks, the lock under
	//! test, since when that has been tested or the engine run down, and the ship's surge
	//! LOCK_SETTLE_SECONDS before the test's end.
	protected int m_iLockSearchMax = -1;
	protected CBM_TrialProbeComponent m_LockShip;
	protected int m_iLock;
	protected float m_fLockSince;
	protected bool m_bLockResetting;
	protected float m_fLockLateSurge = -1;

	[Attribute("90", UIWidgets.EditBox, "Seconds measured in the sea as authored.")]
	protected float m_fAuthoredSeaSeconds;

	[Attribute("60", UIWidgets.EditBox, "Seconds measured in each storm.")]
	protected float m_fStormSeconds;

	[Attribute("30", UIWidgets.EditBox, "Seconds the ocean gets to build after each sea-state request before a block is measured.")]
	protected float m_fSeaBuildSeconds;

	[Attribute("2", UIWidgets.EditBox, "Roll release angle in degrees.")]
	protected float m_fRollReleaseDegrees;

	[Attribute("0.3", UIWidgets.EditBox, "Pitch release angle in degrees. On a 230 m hull 0.3 degrees lowers an end by about half a metre.")]
	protected float m_fPitchReleaseDegrees;

	[Attribute("0.5", UIWidgets.EditBox, "Heave release height above equilibrium in metres.")]
	protected float m_fHeaveReleaseMetres;

	[Attribute("5", UIWidgets.EditBox, "Deck load in tonnes for the centre-line and deck-edge stages.")]
	protected float m_fDeckLoadTonnes;

	[Attribute("20", UIWidgets.EditBox, "Speed in knots the coast, crash-stop and turn manoeuvres start at.")]
	protected float m_fManoeuvreKnots;

	[Attribute("420 300 120 300 240 360 300", UIWidgets.EditBox, "Seconds of the ahead, astern, spin, coast, crash-stop, turn and astern-turn manoeuvres, separated by spaces. The trials last as long as the longest one a ship runs. -cbmManoeuvreSeconds overrides it.")]
	protected string m_sManoeuvreSeconds;

	[Attribute("", UIWidgets.EditBox, "Run id naming the samples directory. Empty uses -cbmRunId or the time.")]
	protected string m_sRunId;

	static const float WAIT_SHIPS_SECONDS = 60;
	static const float SURVEY_SECONDS = 5;
	static const float SETTLE_SECONDS = 40;
	//! The settle stage's last seconds define each ship's equilibrium depth.
	static const float EQUILIBRIUM_WINDOW_SECONDS = 10;
	static const float HEAVE_SECONDS = 30;
	static const float ROLL_SECONDS = 60;
	static const float PITCH_SECONDS = 30;
	static const float LOAD_SECONDS = 30;
	static const float UNLOAD_SECONDS = 20;
	//! Seconds a -cbmLockSearch turn keeps headway to hold, losing no more than LOCK_SETTLE_LOSS m/s
	//! of surge over the last LOCK_SETTLE_SECONDS: near the limit a turn slows for a long while
	//! before it spins out.
	static const float LOCK_TEST_SECONDS = 60;
	static const float LOCK_SETTLE_SECONDS = 15;
	static const float LOCK_SETTLE_LOSS = 0.15;
	//! Seconds a -cbmLockSearch ship waits between tests at least, and at most for its engine to run
	//! down to idle.
	static const float LOCK_RESET_SECONDS = 2;
	static const float LOCK_RESET_MAX_SECONDS = 10;
	static const int MAX_ROWS = 400000;
	static const float METRES_PER_SECOND_PER_KNOT = 0.514444;
	//! Survey points sampled each frame, so a fine survey of a large terrain never stalls a frame.
	static const int SURVEY_POINTS_PER_FRAME = 4096;
	//! Per CBM_EManoeuvre in order: its start speed as a share of the trial speed, its throttle, its
	//! rudder. A static const int array read every element as true on the 2026-10-02 server.
	static const float MANOEUVRE_START_SPEED[7] = {0, 0, 0, 1, 1, 1, 0};
	static const float MANOEUVRE_THROTTLE[7] = {1, -1, 0, 0, -1, 1, -1};
	static const float MANOEUVRE_RUDDER[7] = {0, 0, 1, 0, 0, 1, 1};

	protected static CBM_TrialsComponent s_Instance;

	protected ref FileHandle m_Samples;
	protected ref FileHandle m_Cargo;
	protected ref FileHandle m_Seabed;
	protected ref array<float> m_aManoeuvreSeconds = {};
	protected NS_SeaStateComponent m_Sea;
	//! Sea-state codes of the sea blocks in order: the authored sea and the storms, or -cbmSeas.
	protected ref array<int> m_aSeaStates = {};
	//! Whether the trials run the calm block before the seas; -cbmCalmBlock 0 leaves it out.
	[Attribute("1", UIWidgets.CheckBox, "Run the calm float, decay and load stages before wave measurements. Disable for a dedicated wave-only trial.")]
	protected bool m_bCalmBlock;
	//! Whether the ahead manoeuvre starts at the trial speed instead of from rest, -cbmAheadAtSpeed 1.
	[Attribute("0", UIWidgets.CheckBox, "Start the ahead manoeuvre at the trial speed to measure wave recovery without a long acceleration run. Disable for propulsion calibration.")]
	protected bool m_bAheadAtSpeed;
	protected ref array<CBM_TrialProbeComponent> m_aShips = {};

	protected CBM_ETrialStep m_eStep;
	protected bool m_bStarted;
	protected bool m_bFinished;
	protected bool m_bBudgetStopped;
	protected bool m_bEquilibriumWindowOpened;
	protected float m_fNow;
	protected float m_fStepStart;
	protected int m_iSea;
	protected int m_iRows;

	protected string m_sSeabedPath;
	protected float m_fSurveySpacing;
	protected vector m_vSurveyMin;
	protected vector m_vSurveyMax;
	protected int m_iSurveyColumns;
	protected int m_iSurveyRows;
	protected int m_iSurveyPoint;
	protected int m_iOffHeightmap;

	//------------------------------------------------------------------------------------------------
	static void Log(string line)
	{
		Print("CBM_TRIALS " + line, LogLevel.NORMAL);
	}

	//------------------------------------------------------------------------------------------------
	static void WriteSample(string row)
	{
		if (s_Instance)
			s_Instance.AppendRow(row);
	}

	//------------------------------------------------------------------------------------------------
	static void WriteCargoSample(string row)
	{
		if (s_Instance && s_Instance.m_Cargo)
			s_Instance.m_Cargo.WriteLine(row);
	}

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;

		s_Instance = this;
		SetEventMask(owner, EntityEvent.FRAME);
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		CloseSamples();
		if (s_Instance == this)
			s_Instance = null;

		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFinished || SCR_Global.IsEditMode() || Replication.IsClient())
			return;

		m_fNow = owner.GetWorld().GetWorldTime() / 1000;
		if (!m_bStarted)
		{
			m_bStarted = true;
			m_fStepStart = m_fNow;
			string surveySpacing;
			if (System.GetCLIParam("cbmSurvey", surveySpacing))
			{
				StartSeabedSurvey(surveySpacing);
				return;
			}
		}

		DropDeletedShips();
		float elapsed = m_fNow - m_fStepStart;
		switch (m_eStep)
		{
			case CBM_ETrialStep.WAIT_SHIPS:
				UpdateWaitForShips(elapsed);
				break;

			case CBM_ETrialStep.SEABED_SURVEY:
				UpdateSeabedSurvey(owner.GetWorld());
				break;

			case CBM_ETrialStep.SURVEY:
				if (elapsed >= SURVEY_SECONDS)
				{
					foreach (CBM_TrialProbeComponent ship : m_aShips)
					{
						ship.LogSurvey();
					}

					// Without the calm block the ships settle in the first sea while it builds, a
					// driven ship already facing the way its manoeuvre goes.
					if (!m_bCalmBlock)
					{
						int firstSea = m_iDrivingSeaState;
						if (m_eProgramme == CBM_ETrialProgramme.SEA)
							firstSea = m_aSeaStates[0];

						if (!RequestSea(firstSea, 1))
							break;

						foreach (CBM_TrialProbeComponent settling : m_aShips)
						{
							settling.PlaceToSettle(m_eProgramme == CBM_ETrialProgramme.DRIVING && IsReversed(settling.GetManoeuvre()));
						}

						StartStep(CBM_ETrialStep.SEA_SETTLE, CBM_EStage.SEA_SETTLE);
						break;
					}

					if (!RequestSea(m_iCalmSeaState, 0))
						break;

					StartStep(CBM_ETrialStep.CALM, CBM_EStage.CALM);
				}
				break;

			case CBM_ETrialStep.CALM:
				if (elapsed >= m_fSeaBuildSeconds)
				{
					PlaceAll(0, 0, 0, true);
					if (m_eProgramme == CBM_ETrialProgramme.DRIVING)
					{
						foreach (CBM_TrialProbeComponent ship : m_aShips)
						{
							ship.SpawnCargo();
						}
					}

					StartStep(CBM_ETrialStep.SETTLE, CBM_EStage.SETTLE);
				}
				break;

			case CBM_ETrialStep.SETTLE:
				if (!m_bEquilibriumWindowOpened && elapsed >= SETTLE_SECONDS - EQUILIBRIUM_WINDOW_SECONDS)
				{
					m_bEquilibriumWindowOpened = true;
					foreach (CBM_TrialProbeComponent ship : m_aShips)
					{
						ship.OpenEquilibriumWindow();
					}
				}

				if (elapsed >= SETTLE_SECONDS)
				{
					foreach (CBM_TrialProbeComponent ship : m_aShips)
					{
						ship.CloseEquilibriumWindow();
					}

					if (m_eProgramme == CBM_ETrialProgramme.DRIVING && m_iDrivingSeaState == m_iCalmSeaState)
					{
						StartManoeuvres();
						break;
					}

					// The ships rest while the driving sea builds; SEA_SETTLE starts the manoeuvres.
					if (m_eProgramme == CBM_ETrialProgramme.DRIVING)
					{
						if (RequestSea(m_iDrivingSeaState, 1))
							StartStep(CBM_ETrialStep.SEA_SETTLE, CBM_EStage.SEA_SETTLE);
						break;
					}

					PlaceAll(-m_fHeaveReleaseMetres, 0, 0, false);
					StartStep(CBM_ETrialStep.HEAVE, CBM_EStage.HEAVE);
				}
				break;

			case CBM_ETrialStep.HEAVE:
				if (elapsed >= HEAVE_SECONDS)
				{
					PlaceAll(0, m_fRollReleaseDegrees, 0, false);
					StartStep(CBM_ETrialStep.ROLL, CBM_EStage.ROLL);
				}
				break;

			case CBM_ETrialStep.ROLL:
				if (elapsed >= ROLL_SECONDS)
				{
					PlaceAll(0, 0, m_fPitchReleaseDegrees, false);
					StartStep(CBM_ETrialStep.PITCH, CBM_EStage.PITCH);
				}
				break;

			case CBM_ETrialStep.PITCH:
				if (elapsed >= PITCH_SECONDS)
				{
					SetLoadAll(m_fDeckLoadTonnes, false);
					StartStep(CBM_ETrialStep.LOAD_CENTRE, CBM_EStage.LOAD_CENTRE);
				}
				break;

			case CBM_ETrialStep.LOAD_CENTRE:
				if (elapsed >= LOAD_SECONDS)
				{
					SetLoadAll(m_fDeckLoadTonnes, true);
					StartStep(CBM_ETrialStep.LOAD_EDGE, CBM_EStage.LOAD_EDGE);
				}
				break;

			case CBM_ETrialStep.LOAD_EDGE:
				if (elapsed >= LOAD_SECONDS)
				{
					SetLoadAll(0, false);
					StartStep(CBM_ETrialStep.UNLOAD, CBM_EStage.UNLOAD);
				}
				break;

			case CBM_ETrialStep.UNLOAD:
				if (elapsed >= UNLOAD_SECONDS)
				{
					if (m_aSeaStates.IsEmpty())
					{
						Finish();
						break;
					}

					// A load may have capsized a light hull; every ship meets the seas level.
					PlaceAll(0, 0, 0, false);
					if (RequestSea(m_aSeaStates[0], 1))
						StartStep(CBM_ETrialStep.SEA_SETTLE, CBM_EStage.SEA_SETTLE);
				}
				break;

			case CBM_ETrialStep.SEA_SETTLE:
				if (elapsed < m_fSeaBuildSeconds)
					break;

				if (m_eProgramme == CBM_ETrialProgramme.DRIVING)
					StartManoeuvres();
				else
					StartStep(CBM_ETrialStep.SEA, CBM_EStage.SEA);
				break;

			case CBM_ETrialStep.SEA:
				UpdateSea(elapsed);
				break;

			case CBM_ETrialStep.MANOEUVRE:
				UpdateManoeuvres(elapsed);
				break;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Forgets ships whose entity is gone: the garbage system deletes a wreck some time after the
	//! probe destroys it.
	protected void DropDeletedShips()
	{
		for (int index = m_aShips.Count() - 1; index >= 0; index--)
		{
			if (!m_aShips[index])
				m_aShips.Remove(index);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateWaitForShips(float elapsed)
	{
		array<CBM_TrialProbeComponent> ships = CBM_TrialProbeComponent.GetShips();
		bool ready = !ships.IsEmpty();
		foreach (CBM_TrialProbeComponent ship : ships)
		{
			if (!ship.GetOwner().GetPhysics())
				ready = false;
		}

		if (!ready)
		{
			if (elapsed >= WAIT_SHIPS_SECONDS)
				Fail(string.Format("no_ships count=%1", ships.Count()));

			return;
		}

		if (!OpenSamples())
			return;

		IEntity controller = GetOwner().GetWorld().FindEntityByName(m_sSeaControllerName);
		if (controller)
			m_Sea = NS_SeaStateComponent.Cast(controller.FindComponent(NS_SeaStateComponent));

		if (!m_Sea)
		{
			Fail("no_sea_controller name=" + m_sSeaControllerName);
			return;
		}

		if (!ReadSeaBlocks())
			return;

		ParseFloatList(m_sManoeuvreSeconds, "cbmManoeuvreSeconds", CBM_EManoeuvre.ASTERN_TURN + 1, m_aManoeuvreSeconds);
		if (m_eProgramme == CBM_ETrialProgramme.DRIVING && m_aManoeuvreSeconds.IsEmpty())
		{
			Fail("no_manoeuvres");
			return;
		}

		string aheadSecondsText;
		if (System.GetCLIParam("cbmAheadSeconds", aheadSecondsText))
		{
			float aheadSeconds = aheadSecondsText.ToFloat();
			if (m_eProgramme != CBM_ETrialProgramme.DRIVING || aheadSeconds <= 0)
			{
				Fail("ahead_seconds_need_driving_and_above_0 value=" + aheadSecondsText);
				return;
			}

			m_aManoeuvreSeconds[CBM_EManoeuvre.AHEAD] = aheadSeconds;
		}

		string aheadAtSpeedText;
		if (System.GetCLIParam("cbmAheadAtSpeed", aheadAtSpeedText))
		{
			if (m_eProgramme != CBM_ETrialProgramme.DRIVING || (aheadAtSpeedText != "0" && aheadAtSpeedText != "1"))
			{
				Fail("ahead_at_speed_needs_driving_and_0_or_1 value=" + aheadAtSpeedText);
				return;
			}

			m_bAheadAtSpeed = aheadAtSpeedText == "1";
		}

		string handlingText;
		bool setsHandling = System.GetCLIParam("cbmHandling", handlingText);
		float handling;
		// ToFloat of the empty text an absent parameter leaves throws a VM exception.
		if (setsHandling)
			handling = handlingText.ToFloat();

		if (setsHandling && (handling < 1 || handling > 3))
		{
			Fail("handling_out_of_range value=" + handlingText);
			return;
		}

		string drivingSeaText;
		if (System.GetCLIParam("cbmDrivingSea", drivingSeaText))
			m_iDrivingSeaState = drivingSeaText.ToInt();

		if (m_iDrivingSeaState < 0)
		{
			Fail("driving_sea_out_of_range value=" + m_iDrivingSeaState.ToString());
			return;
		}

		string releaseText;
		if (System.GetCLIParam("cbmReleaseAfter", releaseText))
			m_fReleaseAfterSeconds = releaseText.ToFloat();

		string lockSearchText;
		if (System.GetCLIParam("cbmLockSearch", lockSearchText))
		{
			// ToInt of the empty text an absent value leaves throws a VM exception.
			if (!lockSearchText.IsEmpty())
				m_iLockSearchMax = lockSearchText.ToInt();

			if (m_eProgramme != CBM_ETrialProgramme.DRIVING || m_iLockSearchMax < 0 || m_iLockSearchMax > 90)
			{
				Fail("lock_search_needs_driving_and_0_to_90 value=" + lockSearchText);
				return;
			}
		}

		string soloText = m_sSoloManoeuvre;
		string soloFromCommandLine;
		if (System.GetCLIParam("cbmSolo", soloFromCommandLine))
			soloText = soloFromCommandLine;

		if (!soloText.IsEmpty())
		{
			if (m_eProgramme != CBM_ETrialProgramme.DRIVING)
			{
				Fail("solo_needs_driving");
				return;
			}

			array<int> solo = {};
			string soloList = soloText;
			soloList.Replace(",", " ");
			array<string> soloNames = {};
			soloList.Split(" ", soloNames, true);
			foreach (string soloName : soloNames)
			{
				int soloManoeuvre = ManoeuvreByName(soloName);
				if (soloManoeuvre < 0)
				{
					Fail("unknown_solo_manoeuvre value=" + soloName);
					return;
				}

				solo.Insert(soloManoeuvre);
			}

			ships = KeepSoloShip(ships, solo);
			if (ships.IsEmpty())
			{
				Fail("solo_no_ship manoeuvre=" + soloText);
				return;
			}
		}

		int slot;
		foreach (CBM_TrialProbeComponent ship : ships)
		{
			string problem = ship.Prepare();
			if (problem.IsEmpty() && m_eProgramme == CBM_ETrialProgramme.DRIVING && !ship.IsWatchOnly() && ship.GetManoeuvre() >= m_aManoeuvreSeconds.Count())
				problem = "no_seconds_for_manoeuvre_" + typename.EnumToString(CBM_EManoeuvre, ship.GetManoeuvre());

			if (!problem.IsEmpty())
			{
				Fail(string.Format("ship_not_ready entity=%1 reason=%2", ship.GetOwner().GetName(), problem));
				return;
			}

			ship.AssignSlot(slot);
			if (setsHandling)
				ship.SetHandling(handling);

			slot++;
			m_aShips.Insert(ship);
		}

		string courseText;
		if (System.GetCLIParam("cbmCourse", courseText) && !MoveCourse(courseText, !soloText.IsEmpty()))
			return;

		foreach (CBM_TrialProbeComponent ship : m_aShips)
		{
			ship.LogConfiguration();
		}

		if (m_eProgramme == CBM_ETrialProgramme.DRIVING)
		{
			string seconds;
			foreach (float manoeuvreSeconds : m_aManoeuvreSeconds)
			{
				seconds += manoeuvreSeconds.ToString() + " ";
			}

			Log(string.Format("event=schedule programme=DRIVING ships=%1 calm_state=%2 knots=%3 manoeuvre_s=<%4> driving_state=%5", m_aShips.Count(), m_iCalmSeaState, m_fManoeuvreKnots, seconds.Trim(), m_iDrivingSeaState));
		}
		else
		{
			// Commas keep the list one field of the event line.
			string seas;
			foreach (int code : m_aSeaStates)
			{
				if (!seas.IsEmpty())
					seas += ",";

				seas += code.ToString();
			}

			if (seas.IsEmpty())
				seas = "none";

			string calmBlock = "0";
			if (m_bCalmBlock)
				calmBlock = "1";

			Log(string.Format("event=schedule programme=SEA ships=%1 calm_state=%2 calm_block=%3 seas=%4 authored_state=%5 authored_s=%6 storm_s=%7 build_s=%8", m_aShips.Count(), m_iCalmSeaState, calmBlock, seas, m_iAuthoredSeaState, m_fAuthoredSeaSeconds, m_fStormSeconds, m_fSeaBuildSeconds)
				+ string.Format(" roll_deg=%1 pitch_deg=%2 heave_m=%3", m_fRollReleaseDegrees, m_fPitchReleaseDegrees, m_fHeaveReleaseMetres));
			Log(string.Format("event=load tonnes=%1", m_fDeckLoadTonnes));
		}

		StartStep(CBM_ETrialStep.SURVEY, CBM_EStage.SURVEY);
	}

	//------------------------------------------------------------------------------------------------
	//! Sea blocks, sea n in the n-th code of m_aSeaStates, each after its build time: a block in the
	//! authored sea lasts m_fAuthoredSeaSeconds, any other m_fStormSeconds.
	protected void UpdateSea(float elapsed)
	{
		float duration = m_fStormSeconds;
		if (m_aSeaStates[m_iSea - 1] == m_iAuthoredSeaState)
			duration = m_fAuthoredSeaSeconds;

		if (elapsed < duration)
			return;

		if (m_iSea >= m_aSeaStates.Count())
		{
			Finish();
			return;
		}

		if (RequestSea(m_aSeaStates[m_iSea], m_iSea + 1))
			StartStep(CBM_ETrialStep.SEA_SETTLE, CBM_EStage.SEA_SETTLE);
	}

	//------------------------------------------------------------------------------------------------
	//! Reads the sea blocks, the authored sea and the storms or -cbmSeas, and -cbmCalmBlock.
	//! \return false after failing the trials on a value they cannot run
	protected bool ReadSeaBlocks()
	{
		string seasText;
		bool setsSeas = System.GetCLIParam("cbmSeas", seasText);
		string calmText;
		bool setsCalmBlock = System.GetCLIParam("cbmCalmBlock", calmText);
		if (setsSeas && m_eProgramme != CBM_ETrialProgramme.SEA)
		{
			Fail("seas_need_sea_programme");
			return false;
		}

		m_aSeaStates.Clear();
		if (!setsSeas)
		{
			m_aSeaStates.Insert(m_iAuthoredSeaState);
			if (!SplitInts(m_sStormSeaStates, m_aSeaStates))
			{
				Fail("storm_sea_states_not_whole_numbers value=" + m_sStormSeaStates);
				return false;
			}
		}
		else if (seasText.Trim() != "none")
		{
			if (!SplitInts(seasText, m_aSeaStates) || m_aSeaStates.IsEmpty())
			{
				Fail("seas_not_whole_numbers_or_none value=" + seasText);
				return false;
			}
		}

		if (setsCalmBlock)
		{
			if (calmText != "0" && calmText != "1")
			{
				Fail("calm_block_not_0_or_1 value=" + calmText);
				return false;
			}

			m_bCalmBlock = calmText == "1";
		}

		if (m_eProgramme == CBM_ETrialProgramme.SEA && !m_bCalmBlock && m_aSeaStates.IsEmpty())
		{
			Fail("no_calm_block_and_no_seas");
			return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Places every driven ship at home for its own manoeuvre and gives the helm its orders; the
	//! watch-only ships go on sampling where they lie.
	protected void StartManoeuvres()
	{
		StartStep(CBM_ETrialStep.MANOEUVRE, CBM_EStage.WATCH);
		float speed = m_fManoeuvreKnots * METRES_PER_SECOND_PER_KNOT;
		foreach (CBM_TrialProbeComponent ship : m_aShips)
		{
			if (ship.IsWatchOnly())
				continue;

			// Enforce scopes locals per function, so each ship starts them afresh.
			CBM_EManoeuvre manoeuvre = ship.GetManoeuvre();
			float startSpeed = MANOEUVRE_START_SPEED[manoeuvre] * speed;
			if (manoeuvre == CBM_EManoeuvre.AHEAD && m_bAheadAtSpeed)
				startSpeed = speed;

			bool reversed = IsReversed(manoeuvre);
			float throttle = MANOEUVRE_THROTTLE[manoeuvre];
			float rudder = MANOEUVRE_RUDDER[manoeuvre];
			if (m_iLockSearchMax >= 0 && manoeuvre == CBM_EManoeuvre.TURN && !m_LockShip)
			{
				if (!ship.PrepareLockTest(m_iLockSearchMax))
				{
					Fail(string.Format("lock_search_without_outboards slot=%1", ship.GetSlot()));
					return;
				}

				m_LockShip = ship;
				m_iLock = m_iLockSearchMax;
			}

			// A ship that settled in the driving sea starts where it floats, keeping that water.
			if (m_bCalmBlock)
				ship.PlaceForManoeuvre(startSpeed, reversed);
			else
				ship.StartInPlace(startSpeed);

			ship.Order(throttle, rudder);
			CBM_EStage stage = CBM_EStage.AHEAD + manoeuvre;
			ship.SetStage(stage, m_iSea);
			Log(string.Format("event=manoeuvre slot=%1 stage=%2 start_speed=%3 reversed=%4 throttle=%5 rudder=%6 seconds=%7", ship.GetSlot(), typename.EnumToString(CBM_EStage, stage), startSpeed, reversed, throttle, rudder, m_aManoeuvreSeconds[manoeuvre]));
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Ends each ship's manoeuvre at its length, or runs the -cbmLockSearch instead, and finishes once
	//! none is left running.
	protected void UpdateManoeuvres(float elapsed)
	{
		bool running = m_LockShip != null;
		if (running)
			UpdateLockSearch(elapsed);

		foreach (CBM_TrialProbeComponent ship : m_aShips)
		{
			if (ship.IsWatchOnly() || ship.GetStage() == CBM_EStage.IDLE || m_iLockSearchMax >= 0)
				continue;

			if (elapsed >= m_aManoeuvreSeconds[ship.GetManoeuvre()])
			{
				ship.EndManoeuvre();
				continue;
			}

			running = true;
			if (m_fReleaseAfterSeconds > 0 && elapsed >= m_fReleaseAfterSeconds && ship.GetManoeuvre() == CBM_EManoeuvre.AHEAD)
				ship.ReleaseThrottle();
		}

		if (!running)
			Finish();
	}

	//------------------------------------------------------------------------------------------------
	//! Runs the -cbmLockSearch on: a turn that holds gives the limit; after one that fails the engine
	//! runs down to idle and the ship goes home to try a degree less.
	protected void UpdateLockSearch(float elapsed)
	{
		float waited = elapsed - m_fLockSince;
		if (m_bLockResetting)
		{
			if (waited < LOCK_RESET_SECONDS || (!m_LockShip.IsEngineIdle() && waited < LOCK_RESET_MAX_SECONDS))
				return;

			m_bLockResetting = false;
			m_fLockSince = elapsed;
			m_fLockLateSurge = -1;
			m_LockShip.PrepareLockTest(m_iLock);
			m_LockShip.PlaceForManoeuvre(m_fManoeuvreKnots * METRES_PER_SECOND_PER_KNOT, false);
			m_LockShip.Order(MANOEUVRE_THROTTLE[CBM_EManoeuvre.TURN], MANOEUVRE_RUDDER[CBM_EManoeuvre.TURN]);
			m_LockShip.SetStage(CBM_EStage.TURN, m_iSea);
			return;
		}

		float surge = m_LockShip.GetSurge();
		if (surge > 0 && waited < LOCK_TEST_SECONDS)
		{
			if (m_fLockLateSurge < 0 && waited >= LOCK_TEST_SECONDS - LOCK_SETTLE_SECONDS)
				m_fLockLateSurge = surge;

			return;
		}

		bool held = surge > 0 && surge >= m_fLockLateSurge - LOCK_SETTLE_LOSS;
		Log(string.Format("event=lock_test slot=%1 lock=%2 held=%3 t=%4", m_LockShip.GetSlot(), m_iLock, held.ToString(true), waited));
		if (held || m_iLock == 0)
		{
			if (!held)
				m_iLock = -1;

			Log(string.Format("event=lock_limit slot=%1 lock=%2", m_LockShip.GetSlot(), m_iLock));
			m_LockShip.EndManoeuvre();
			m_LockShip = null;
			return;
		}

		m_iLock--;
		m_bLockResetting = true;
		m_fLockSince = elapsed;
		m_LockShip.Order(0, 0);
		m_LockShip.SetStage(CBM_EStage.IDLE, m_iSea);
	}

	//------------------------------------------------------------------------------------------------
	//! Starts the survey -cbmSurvey asks for: a grid over the terrain's bounds, from its lowest x and
	//! z corner, spacing metres apart.
	protected void StartSeabedSurvey(string spacingText)
	{
		float spacing = spacingText.ToFloat();
		if (spacing <= 0)
		{
			Fail("survey_spacing value=" + spacingText);
			return;
		}

		GenericTerrainEntity terrain;
		GenericWorldEntity worldEntity = GetGame().GetWorldEntity();
		if (worldEntity)
			terrain = worldEntity.GetTerrain(0, 0);

		if (!terrain)
		{
			Fail("survey_no_terrain");
			return;
		}

		m_sSeabedPath = OpenRunDirectory() + "/seabed.csv";
		m_Seabed = FileIO.OpenFile(m_sSeabedPath, FileMode.WRITE);
		if (!m_Seabed)
		{
			Fail("seabed_open path=" + m_sSeabedPath);
			return;
		}

		m_Seabed.WriteLine("x,z,surface,ocean_base,off_heightmap");
		m_fSurveySpacing = spacing;
		terrain.GetTerrainBoundBox(m_vSurveyMin, m_vSurveyMax);
		m_iSurveyColumns = Math.Floor((m_vSurveyMax[0] - m_vSurveyMin[0]) / spacing) + 1;
		m_iSurveyRows = Math.Floor((m_vSurveyMax[2] - m_vSurveyMin[2]) / spacing) + 1;
		StartStep(CBM_ETrialStep.SEABED_SURVEY, CBM_EStage.IDLE);
	}

	//------------------------------------------------------------------------------------------------
	//! Writes the survey's next points, down each column along z, and ends the run after the last.
	//! The heightmap stops short of the bounds' far edge; from there GetSurfaceY returns a floor
	//! value, -256 on Everon, not seabed, so points there are flagged off the heightmap.
	protected void UpdateSeabedSurvey(BaseWorld world)
	{
		float oceanBase = world.GetOceanBaseHeight();
		int points = m_iSurveyColumns * m_iSurveyRows;
		int end = m_iSurveyPoint + SURVEY_POINTS_PER_FRAME;
		if (end > points)
			end = points;

		while (m_iSurveyPoint < end)
		{
			int column = m_iSurveyPoint / m_iSurveyRows;
			int row = m_iSurveyPoint % m_iSurveyRows;
			float x = m_vSurveyMin[0] + column * m_fSurveySpacing;
			float z = m_vSurveyMin[2] + row * m_fSurveySpacing;
			bool offHeightmap = x >= m_vSurveyMax[0] || z >= m_vSurveyMax[2];
			if (offHeightmap)
				m_iOffHeightmap++;

			m_Seabed.WriteLine(x.ToString(-1, 2) + "," + z.ToString(-1, 2) + "," + world.GetSurfaceY(x, z).ToString(-1, 2) + "," + oceanBase.ToString(-1, 2) + "," + offHeightmap.ToString(true));
			m_iSurveyPoint++;
		}

		if (m_iSurveyPoint < points)
			return;

		m_Seabed.Close();
		m_Seabed = null;
		m_bFinished = true;
		Log(string.Format("event=seabed path=%1 spacing=%2 columns=%3 rows=%4 min=%5 max=%6 ocean=%7 ocean_base=%8 off_heightmap=%9", m_sSeabedPath, m_fSurveySpacing, m_iSurveyColumns, m_iSurveyRows, m_vSurveyMin, m_vSurveyMax, world.IsOcean(), oceanBase, m_iOffHeightmap));
		Log(string.Format("event=complete rows=%1", points));
	}

	//------------------------------------------------------------------------------------------------
	protected void StartStep(CBM_ETrialStep step, CBM_EStage stage)
	{
		m_eStep = step;
		m_fStepStart = m_fNow;
		foreach (CBM_TrialProbeComponent ship : m_aShips)
		{
			ship.SetStage(stage, m_iSea);
		}

		Log(string.Format("event=step step=%1 sea=%2 t=%3", typename.EnumToString(CBM_ETrialStep, step), m_iSea, m_fNow));
	}

	//------------------------------------------------------------------------------------------------
	//! Places every ship relative to the water: the settle at its authored settle depth, later ones
	//! at its measured equilibrium depth plus depthChange, negative to release it above equilibrium.
	protected void PlaceAll(float depthChange, float rollDegrees, float pitchDegrees, bool settle)
	{
		foreach (CBM_TrialProbeComponent ship : m_aShips)
		{
			float depth = ship.GetEquilibriumDepth() + depthChange;
			if (settle)
				depth = ship.GetSettleDepth();

			ship.PlaceRelativeToWater(depth, rollDegrees, pitchDegrees);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void SetLoadAll(float tonnes, bool atEdge)
	{
		foreach (CBM_TrialProbeComponent ship : m_aShips)
		{
			ship.SetLoad(tonnes, atEdge);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Deletes every ship but those running the manoeuvre, watch-only ships included, and returns
	//! the ships kept.
	protected array<CBM_TrialProbeComponent> KeepSoloShip(array<CBM_TrialProbeComponent> ships, array<int> solo)
	{
		array<CBM_TrialProbeComponent> kept = {};
		array<IEntity> deleted = {};
		foreach (CBM_TrialProbeComponent ship : ships)
		{
			int shipManoeuvre = ship.GetManoeuvre();
			if (!ship.IsWatchOnly() && solo.Contains(shipManoeuvre))
				kept.Insert(ship);
			else
				deleted.Insert(ship.GetOwner());
		}

		foreach (IEntity entity : deleted)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(entity);
		}

		// Commas keep the names one field of the event line.
		string names;
		foreach (int manoeuvre : solo)
		{
			if (!names.IsEmpty())
				names += ",";

			names += typename.EnumToString(CBM_EManoeuvre, manoeuvre);
		}

		Log(string.Format("event=solo manoeuvre=%1 kept=%2 deleted=%3", names, kept.Count(), deleted.Count()));
		return kept;
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the manoeuvre backs along the lane, its ship turned end for end.
	protected static bool IsReversed(CBM_EManoeuvre manoeuvre)
	{
		return manoeuvre == CBM_EManoeuvre.ASTERN || manoeuvre == CBM_EManoeuvre.ASTERN_TURN;
	}

	//------------------------------------------------------------------------------------------------
	//! Moves the kept ships' homes to the course -cbmCourse gives as x, z and heading: the first
	//! ship's to x and z, every other ship's by the same offset, all on the heading.
	//! \return false, after failing the trials, when the text is not three numbers or no -cbmSolo is set
	protected bool MoveCourse(string text, bool solo)
	{
		if (!solo)
		{
			Fail("course_needs_solo");
			return false;
		}

		string spaced = text;
		spaced.Replace(",", " ");
		array<string> parts = {};
		spaced.Split(" ", parts, true);
		if (parts.Count() != 3 || m_aShips.IsEmpty())
		{
			Fail("course_not_x_z_heading value=" + text);
			return false;
		}

		float x = parts[0].ToFloat();
		float z = parts[1].ToFloat();
		float heading = parts[2].ToFloat();
		vector first = m_aShips[0].GetHome();
		foreach (CBM_TrialProbeComponent ship : m_aShips)
		{
			vector home = ship.GetHome();
			ship.MoveHome(home[0] - first[0] + x, home[2] - first[2] + z, heading);
		}

		Log(string.Format("event=course x=%1 z=%2 heading=%3 ships=%4", x, z, heading, m_aShips.Count()));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! \return the manoeuvre of that name in any case, or -1 for none
	protected static int ManoeuvreByName(string name)
	{
		string wanted = name;
		wanted.ToUpper();
		for (int manoeuvre = 0; manoeuvre <= CBM_EManoeuvre.ASTERN_TURN; manoeuvre++)
		{
			if (typename.EnumToString(CBM_EManoeuvre, manoeuvre) == wanted)
				return manoeuvre;
		}

		return -1;
	}

	//------------------------------------------------------------------------------------------------
	protected static void ParseFloatList(string authored, string cliName, int maxCount, array<float> values)
	{
		string text = authored;
		string fromCommandLine;
		if (System.GetCLIParam(cliName, fromCommandLine))
			text = fromCommandLine;

		text.Replace(",", " ");
		array<string> parts = {};
		text.Split(" ", parts, true);
		values.Clear();
		foreach (int index, string part : parts)
		{
			if (index < maxCount)
				values.Insert(part.ToFloat());
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Asks the sea controller for a sea-state template, applied at once, and makes it the trials'
	//! sea of the given index: 0 the calm sea, 1 the sea as authored or the driving sea, then each
	//! storm. A code the controller has no template for fails the trials.
	//! \return whether the controller accepted the code
	protected bool RequestSea(int code, int seaIndex)
	{
		bool accepted = m_Sea && m_Sea.SetSeaState(code, 0);
		float wind = -1;
		if (accepted)
			wind = m_Sea.GetCurrentOceanWindSpeed();

		Log(string.Format("event=sea index=%1 state=%2 wind=%3 accepted=%4", seaIndex, code, wind, accepted));
		if (!accepted)
		{
			Fail("sea_state_rejected code=" + code.ToString());
			return false;
		}

		m_iSea = seaIndex;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Appends the whole numbers in text, separated by spaces or commas, to values.
	//! \return false when a part is not a whole number, which ToInt would read as 0
	protected static bool SplitInts(string text, array<int> values)
	{
		text.Replace(",", " ");
		array<string> parts = {};
		text.Split(" ", parts, true);
		foreach (string part : parts)
		{
			int value = part.ToInt();
			if (value.ToString() != part)
				return false;

			values.Insert(value);
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Names the run, from the component, -cbmRunId or the time, and creates its directory.
	//! \return the run directory, $profile:CatalinaBoatMixer/<run>
	protected string OpenRunDirectory()
	{
		string runFromCommandLine;
		if (m_sRunId.IsEmpty() && System.GetCLIParam("cbmRunId", runFromCommandLine))
			m_sRunId = runFromCommandLine;

		if (m_sRunId.IsEmpty())
			m_sRunId = "wb-" + System.GetUnixTime().ToString();

		string directory = "$profile:CatalinaBoatMixer/" + m_sRunId;
		FileIO.MakeDirectory("$profile:CatalinaBoatMixer");
		FileIO.MakeDirectory(directory);
		return directory;
	}

	//------------------------------------------------------------------------------------------------
	protected bool OpenSamples()
	{
		string directory = OpenRunDirectory();
		string path = directory + "/samples.csv";
		m_Samples = FileIO.OpenFile(path, FileMode.WRITE);
		if (!m_Samples)
		{
			Fail("samples_open path=" + path);
			return false;
		}

		m_Samples.WriteLine("run_s,stage,t_stage,slot,sea,x,y,z,yaw,roll,pitch,vy,roll_rate,pitch_rate,water,depth,keel_depth,freeboard,wp_mean,wave_roll,wave_pitch,load_t,up_y,grad_x,grad_z,contacts,speed,surge,sway,throttle,rudder,sim_throttle,sim_steering,gear,rpm,engine,seabed_clearance,lift_wet,bow_top_freeboard,transom_top_freeboard,transom_keel_depth,az_rms,az_max,clutch,brake,wheel_rpm,push_share,reserve_lift,bow_keel_dry,bow_keel_dry_max,stem_fb_drawn,stem_shift_m,stem_disp_x,stem_disp_y,stem_disp_z,com_mismatch_steps,com_mismatch_m,plane_readings_min,plane_held_max_s,plane_lost_steps,aft_deck_under_max_m");
		Log("event=samples path=" + path + " run=" + m_sRunId);
		if (m_eProgramme == CBM_ETrialProgramme.DRIVING)
		{
			m_Cargo = FileIO.OpenFile(directory + "/cargo.csv", FileMode.WRITE);
			if (m_Cargo)
				m_Cargo.WriteLine("run_s,stage,slot,index,x,y,z,heading,up_y,slip,state");
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected void AppendRow(string row)
	{
		if (!m_Samples || m_bBudgetStopped)
			return;

		if (m_iRows >= MAX_ROWS)
		{
			m_bBudgetStopped = true;
			Log(string.Format("event=budget_stop rows=%1", m_iRows));
			return;
		}

		m_Samples.WriteLine(row);
		m_iRows++;
	}

	//------------------------------------------------------------------------------------------------
	protected void CloseSamples()
	{
		if (m_Samples)
			m_Samples.Close();

		if (m_Cargo)
			m_Cargo.Close();

		if (m_Seabed)
			m_Seabed.Close();

		m_Samples = null;
		m_Cargo = null;
		m_Seabed = null;
	}

	//------------------------------------------------------------------------------------------------
	protected void Finish()
	{
		m_bFinished = true;
		foreach (CBM_TrialProbeComponent ship : m_aShips)
		{
			ship.SetStage(CBM_EStage.IDLE, m_iSea);
			ship.ReleaseHelm();
		}

		CloseSamples();
		Log(string.Format("event=complete rows=%1", m_iRows));
	}

	//------------------------------------------------------------------------------------------------
	protected void Fail(string reason)
	{
		m_bFinished = true;
		CloseSamples();
		Print("CBM_TRIALS event=failed reason=" + reason, LogLevel.ERROR);
	}
}
