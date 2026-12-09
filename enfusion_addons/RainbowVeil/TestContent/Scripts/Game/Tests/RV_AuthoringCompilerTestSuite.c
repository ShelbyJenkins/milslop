// World-free regression coverage for the same pure ownership contract used by
// RV_ZoneAuthoringCompiler when it translates loaded typed entities.

class RV_AuthoringCompilerTestState
{
	int m_iPassed;
	int m_iFailed;

	void Check(bool condition, string caseName)
	{
		if (condition)
		{
			m_iPassed++;
			return;
		}
		m_iFailed++;
		PrintFormat(
			"RV_AUTHORING_TEST case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}
}

class RV_AuthoringCompilerTestSuite
{
	static bool RunAll()
	{
		RV_AuthoringCompilerTestState state =
			new RV_AuthoringCompilerTestState();
		TestNamesAndDisabledPiecesAreInert(state);
		TestDuplicateIdsAndSingletonsFail(state);
		TestCanonicalIds(state);
		TestNestedZoneFails(state);
		TestOverlappingSiblingPoliciesPass(state);
		TestInvalidGeometryFails(state);
		TestVeilModifierOwnership(state);
		TestVeilModifierConflictsFail(state);

		LogLevel level = LogLevel.NORMAL;
		if (state.m_iFailed > 0)
			level = LogLevel.ERROR;
		PrintFormat(
			"RV_AUTHORING_TEST event=complete passed=%1 failed=%2",
			state.m_iPassed,
			state.m_iFailed,
			level: level
		);
		return state.m_iFailed == 0;
	}

	protected static void TestNamesAndDisabledPiecesAreInert(
		RV_AuthoringCompilerTestState state)
	{
		RV_AuthoringContractNode active = MakeZone("alpha");
		active.m_sEditorLabel = "arbitrary duplicate label";
		RV_AuthoringContractNode disabledBlank = MakeZone("");
		disabledBlank.m_bEnabled = false;
		disabledBlank.m_sEditorLabel = "arbitrary duplicate label";
		array<ref RV_AuthoringContractNode> nodes = {
			active,
			disabledBlank
		};
		RV_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			RV_AuthoringContractCompiler.Compile(
				nodes,
				compiled,
				failureReason
			) && compiled.m_aZoneIds.Count() == 1
				&& compiled.m_aZoneIds[0] == "alpha",
			"labels and disabled pieces are inert"
		);
	}

	protected static void TestDuplicateIdsAndSingletonsFail(
		RV_AuthoringCompilerTestState state)
	{
		array<ref RV_AuthoringContractNode> duplicateIdNodes = {
			MakeZone("alpha"),
			MakeZone("alpha")
		};
		RV_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				duplicateIdNodes,
				compiled,
				failureReason
			) && failureReason == "duplicate_zone_id:alpha",
			"duplicate enabled zone IDs fail"
		);

		RV_AuthoringContractNode duplicateConfigurationOwner =
			MakeZone("alpha");
		duplicateConfigurationOwner.m_bOwnerSingletonValid = false;
		array<ref RV_AuthoringContractNode> duplicateOwnerNodes = {
			duplicateConfigurationOwner
		};
		failureReason = "";
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				duplicateOwnerNodes,
				compiled,
				failureReason
			) && failureReason == "duplicate_zone_configuration_owner",
			"one zone entity cannot own multiple configuration components"
		);
	}

	protected static void TestNestedZoneFails(
		RV_AuthoringCompilerTestState state)
	{
		RV_AuthoringContractNode nested = MakeZone("nested");
		nested.m_iParentIndex = 0;
		array<ref RV_AuthoringContractNode> nodes = {
			MakeZone("outer"),
			nested
		};
		RV_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				nodes,
				compiled,
				failureReason
			) && failureReason == "nested_zone_root:nested",
			"zone entity beneath another zone entity fails"
		);

		nested = MakeZone("");
		nested.m_bEnabled = false;
		nested.m_iParentIndex = 0;
		nodes.Clear();
		nodes.Insert(MakeZone("outer"));
		nodes.Insert(nested);
		failureReason = "";
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				nodes,
				compiled,
				failureReason
			) && failureReason == "nested_zone_root:",
			"disabled starter cannot hide a nested zone root"
		);

		RV_AuthoringContractNode containsRawNested = MakeZone("outer");
		containsRawNested.m_bHasNestedZoneDescendant = true;
		nodes.Clear();
		nodes.Insert(containsRawNested);
		failureReason = "";
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				nodes,
				compiled,
				failureReason
			) && failureReason == "nested_zone_root:outer",
			"unconfigured typed zone descendant cannot hide beneath a root"
		);
	}

	protected static void TestCanonicalIds(
		RV_AuthoringCompilerTestState state)
	{
		array<ref RV_AuthoringContractNode> blankNodes = {
			MakeZone("")
		};
		RV_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				blankNodes,
				compiled,
				failureReason
			) && failureReason == "enabled_zone_id_empty",
			"enabled blank zone ID fails"
		);

		array<string> invalidIds = {
			"Uppercase",
			"has space",
			"playlist:separator",
			"-leading-separator",
			"_leading-separator"
		};
		foreach (string invalidId : invalidIds)
		{
			array<ref RV_AuthoringContractNode> nodes = {
				MakeZone(invalidId)
			};
			compiled = null;
			failureReason = "";
			state.Check(
				!RV_AuthoringContractCompiler.Compile(
					nodes,
					compiled,
					failureReason
				) && failureReason.IndexOf("invalid_zone_id:") == 0,
				string.Format("non-canonical zone ID fails: %1", invalidId)
			);
		}

		array<ref RV_AuthoringContractNode> validNodes = {
			MakeZone("pils-cqb_2"),
			MakeZone("2fort")
		};
		RV_CompiledAuthoringContract validCompiled;
		string validFailureReason;
		state.Check(
			RV_AuthoringContractCompiler.Compile(
				validNodes,
				validCompiled,
				validFailureReason
			),
			"canonical IDs may use interior separators or begin with a digit"
		);

	}

	protected static void TestOverlappingSiblingPoliciesPass(
		RV_AuthoringCompilerTestState state)
	{
		// Geometry relationships are intentionally absent from the ownership
		// contract. Build real valid footprints for each policy case, then prove
		// that equal, intersecting, and containing siblings all compile.
		array<vector> square = {
			Vector(-10, 0, -10),
			Vector(10, 0, -10),
			Vector(10, 0, 10),
			Vector(-10, 0, 10)
		};
		array<ref RV_AuthoringContractNode> identicalNodes = {
			MakePolygonZone("alpha", square),
			MakePolygonZone("alpha-cqb", square)
		};
		RV_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			RV_AuthoringContractCompiler.Compile(
				identicalNodes,
				compiled,
				failureReason
			) && compiled.m_aZoneIds.Count() == 2,
			"sibling arenas with identical geometry pass"
		);

		array<vector> shiftedSquare = {
			Vector(5, 0, -10),
			Vector(25, 0, -10),
			Vector(25, 0, 10),
			Vector(5, 0, 10)
		};
		array<ref RV_AuthoringContractNode> overlappingNodes = {
			MakePolygonZone("bravo", square),
			MakePolygonZone("bravo-vehicles", shiftedSquare)
		};
		failureReason = "";
		state.Check(
			RV_AuthoringContractCompiler.Compile(
				overlappingNodes,
				compiled,
				failureReason
			) && compiled.m_aZoneIds.Count() == 2,
			"sibling arenas with intersecting geometry pass"
		);

		array<vector> containingSquare = {
			Vector(-20, 0, -20),
			Vector(20, 0, -20),
			Vector(20, 0, 20),
			Vector(-20, 0, 20)
		};
		array<ref RV_AuthoringContractNode> containingNodes = {
			MakePolygonZone("charlie", containingSquare),
			MakePolygonZone("charlie-cqb", square)
		};
		failureReason = "";
		state.Check(
			RV_AuthoringContractCompiler.Compile(
				containingNodes,
				compiled,
				failureReason
			) && compiled.m_aZoneIds.Count() == 2,
			"one sibling footprint may spatially contain another"
		);
	}

	protected static void TestInvalidGeometryFails(
		RV_AuthoringCompilerTestState state)
	{
		RV_AuthoringContractNode invalid = MakeZone("invalid");
		invalid.m_bGeometryValid = false;
		array<ref RV_AuthoringContractNode> nodes = {invalid};
		RV_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				nodes,
				compiled,
				failureReason
			) && failureReason == "invalid_zone_geometry:invalid",
			"invalid or self-intersecting geometry fails"
		);
	}

	protected static void TestVeilModifierOwnership(
		RV_AuthoringCompilerTestState state)
	{
		// A line and a movement path both bind to the nearest zone, through a
		// plain group, and follow reparenting.
		RV_AuthoringContractNode group = new RV_AuthoringContractNode();
		group.m_eKind = RV_EAuthoringContractNodeKind.GROUP;
		group.m_iParentIndex = 0;
		array<ref RV_AuthoringContractNode> nodes = {
			MakeZone("alpha"),
			group,
			MakeZone("bravo"),
			MakeModifier(RV_EAuthoringContractNodeKind.LINE_VEIL, 1),
			MakeModifier(RV_EAuthoringContractNodeKind.MOVEMENT_PATH, 0),
			MakeModifier(RV_EAuthoringContractNodeKind.MOVEMENT_PATH, 2)
		};
		RV_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			RV_AuthoringContractCompiler.Compile(
				nodes,
				compiled,
				failureReason
			) && compiled.m_aModifierNodeIndices.Count() == 3
				&& compiled.FindModifierOwnerZoneNodeIndex(3) == 0
				&& compiled.FindModifierOwnerZoneNodeIndex(4) == 0
				&& compiled.FindModifierOwnerZoneNodeIndex(5) == 2,
			"line plus movement path under one zone and a path under a sibling compile"
		);

		nodes[5].m_iParentIndex = 1;
		compiled = null;
		failureReason = "";
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				nodes,
				compiled,
				failureReason
			) && failureReason == "duplicate_motion_modifier:alpha",
			"moving a motion modifier beside another fails as a duplicate"
		);

		nodes[5].m_bEnabled = false;
		compiled = null;
		failureReason = "";
		state.Check(
			RV_AuthoringContractCompiler.Compile(
				nodes,
				compiled,
				failureReason
			) && compiled.m_aModifierNodeIndices.Count() == 2,
			"a disabled modifier is parked and inert"
		);

		RV_AuthoringContractNode disabledOwner = MakeZone("");
		disabledOwner.m_bEnabled = false;
		array<ref RV_AuthoringContractNode> inertNodes = {
			disabledOwner,
			MakeModifier(RV_EAuthoringContractNodeKind.LINE_VEIL, 0)
		};
		compiled = null;
		failureReason = "";
		state.Check(
			RV_AuthoringContractCompiler.Compile(
				inertNodes,
				compiled,
				failureReason
			) && compiled.m_aModifierNodeIndices.IsEmpty(),
			"a disabled zone makes its modifier subtree inert"
		);
	}

	protected static void TestVeilModifierConflictsFail(
		RV_AuthoringCompilerTestState state)
	{
		RV_AuthoringContractNode orphan = MakeModifier(
			RV_EAuthoringContractNodeKind.LINE_VEIL,
			-1
		);
		orphan.m_sEditorLabel = "stray line";
		array<ref RV_AuthoringContractNode> orphanNodes = {
			MakeZone("alpha"),
			orphan
		};
		RV_CompiledAuthoringContract compiled;
		string failureReason;
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				orphanNodes,
				compiled,
				failureReason
			) && failureReason == "orphan_veil_modifier:stray line",
			"an enabled modifier outside every zone subtree fails"
		);

		array<ref RV_AuthoringContractNode> duplicateShapeNodes = {
			MakeZone("alpha"),
			MakeModifier(RV_EAuthoringContractNodeKind.LINE_VEIL, 0),
			MakeModifier(RV_EAuthoringContractNodeKind.LINE_VEIL, 0)
		};
		compiled = null;
		failureReason = "";
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				duplicateShapeNodes,
				compiled,
				failureReason
			) && failureReason == "duplicate_shape_modifier:alpha",
			"two enabled line veils under one zone fail"
		);

		array<ref RV_AuthoringContractNode> duplicateMotionNodes = {
			MakeZone("alpha"),
			MakeModifier(RV_EAuthoringContractNodeKind.MOVEMENT_PATH, 0),
			MakeModifier(RV_EAuthoringContractNodeKind.MOVEMENT_PATH, 0)
		};
		compiled = null;
		failureReason = "";
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				duplicateMotionNodes,
				compiled,
				failureReason
			) && failureReason == "duplicate_motion_modifier:alpha",
			"two movement paths under one zone fail"
		);

		RV_AuthoringContractNode invalidLine = MakeModifier(
			RV_EAuthoringContractNodeKind.LINE_VEIL,
			0
		);
		invalidLine.m_bGeometryValid = false;
		array<ref RV_AuthoringContractNode> invalidNodes = {
			MakeZone("alpha"),
			invalidLine
		};
		compiled = null;
		failureReason = "";
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				invalidNodes,
				compiled,
				failureReason
			) && failureReason == "invalid_veil_modifier_geometry:alpha",
			"invalid modifier geometry fails and names the zone"
		);

		RV_AuthoringContractNode wrongType = MakeModifier(
			RV_EAuthoringContractNodeKind.MOVEMENT_PATH,
			0
		);
		wrongType.m_bOwnerTypeValid = false;
		array<ref RV_AuthoringContractNode> wrongTypeNodes = {
			MakeZone("alpha"),
			wrongType
		};
		compiled = null;
		failureReason = "";
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				wrongTypeNodes,
				compiled,
				failureReason
			) && failureReason == "veil_modifier_owner_wrong_type",
			"a modifier link on the wrong entity type fails"
		);

		RV_AuthoringContractNode beneathUnrequested = MakeModifier(
			RV_EAuthoringContractNodeKind.MOVEMENT_PATH,
			-1
		);
		beneathUnrequested.m_bHasUncompiledZoneAncestor = true;
		array<ref RV_AuthoringContractNode> unrequestedNodes = {
			MakeZone("alpha"),
			beneathUnrequested
		};
		compiled = null;
		failureReason = "";
		state.Check(
			!RV_AuthoringContractCompiler.Compile(
				unrequestedNodes,
				compiled,
				failureReason
			) && failureReason == "veil_modifier_parent_zone_not_enabled",
			"a modifier beneath an unavailable typed zone root fails"
		);
	}

	protected static RV_AuthoringContractNode MakeModifier(
		RV_EAuthoringContractNodeKind kind,
		int parentIndex)
	{
		RV_AuthoringContractNode node = new RV_AuthoringContractNode();
		node.m_eKind = kind;
		node.m_iParentIndex = parentIndex;
		return node;
	}

	protected static RV_AuthoringContractNode MakeZone(string zoneId)
	{
		RV_AuthoringContractNode node = new RV_AuthoringContractNode();
		node.m_eKind = RV_EAuthoringContractNodeKind.ZONE;
		node.m_sZoneId = zoneId;
		return node;
	}

	protected static RV_AuthoringContractNode MakePolygonZone(
		string zoneId,
		notnull array<vector> vertices)
	{
		RV_AuthoringContractNode node = MakeZone(zoneId);
		RV_ZonePolygon polygon = new RV_ZonePolygon();
		polygon.Configure(vertices);
		node.m_bGeometryValid = polygon.IsValid();
		return node;
	}
}
