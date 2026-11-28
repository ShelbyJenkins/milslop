// Regression checks for receipt pairing. Native loading and object lifetimes
// are checked separately by MS_ArenaIsolationValidation in the real world.
class MS_ArenaSnapshotPairingTestSuite
{
	static bool RunAll()
	{
		int passed;
		passed += Check("ordered_copies", {"/Vehicle:A|", "/Vehicle:A#1|"},
			{"Prefabs/A1.et", "Prefabs/A2.et"}, {"/Vehicle:A|", "/Vehicle:A#1|"},
			true, {"Prefabs/A1.et", "Prefabs/A2.et"});
		passed += Check("reordered_unique", {"/Vehicle:A|", "/GenericEntity:B|"},
			{"Prefabs/A.et", "Prefabs/B.et"}, {"/GenericEntity:B|", "/Vehicle:A|"},
			true, {"Prefabs/B.et", "Prefabs/A.et"});
		// A save groups the copies of A, which differ in their instance overrides.
		passed += Check("regrouped_copies", {"/Vehicle:A|", "/GenericEntity:B|", "/Vehicle:A#1|"},
			{"Prefabs/A1.et", "Prefabs/B.et", "Prefabs/A2.et"}, {"/Vehicle:A|", "/Vehicle:A#1|", "/GenericEntity:B|"},
			true, {"Prefabs/A1.et", "Prefabs/A2.et", "Prefabs/B.et"});
		passed += Check("removed", {"/Vehicle:A|", "/Vehicle:A#1|"},
			{"Prefabs/A.et", "Prefabs/A.et"}, {"/Vehicle:A|"}, false, {});
		passed += Check("added", {"/Vehicle:A|"}, {"Prefabs/A.et"},
			{"/Vehicle:A|", "/Vehicle:A#1|"}, false, {});
		passed += Check("replaced", {"/Vehicle:A|"}, {"Prefabs/A.et"},
			{"/Vehicle:B|"}, false, {});
		passed += Check("changed_children", {"/GenericEntity:A|{Vehicle:B}"}, {"Prefabs/A.et"},
			{"/GenericEntity:A|{Vehicle:C}"}, false, {});
		passed += Check("repeated_current", {"/Vehicle:A|", "/Vehicle:A#1|"},
			{"Prefabs/A1.et", "Prefabs/A2.et"}, {"/Vehicle:A|", "/Vehicle:A|"}, false, {});
		passed += Check("repeated_saved", {"/Vehicle:A|", "/Vehicle:A|"},
			{"Prefabs/A1.et", "Prefabs/A2.et"}, {"/Vehicle:A|", "/Vehicle:A#1|"}, false, {});
		passed += Check("incomplete_receipt", {"/Vehicle:A|", "/Vehicle:B|"}, {"Prefabs/A.et"},
			{"/Vehicle:A|", "/Vehicle:B|"}, false, {});
		// Copy 0 moved to another parent and back, so the copies swapped numbers.
		passed += Check("swapped_copies", {"/Vehicle:A|", "/Vehicle:A#1|"}, {"Prefabs/A1.et", "Prefabs/A2.et"},
			{"/Vehicle:A|", "/Vehicle:A#1|"}, true, {"Prefabs/A2.et", "Prefabs/A1.et"},
			{"0 0 0", "10 0 0"}, {Vector(10, 0, 0), Vector(0, 0, 0)});
		// Copy 0 deleted and a new copy placed: the new copy matches nothing.
		passed += Check("replaced_copy", {"/Vehicle:A|", "/Vehicle:A#1|"}, {"Prefabs/A1.et", "Prefabs/A2.et"},
			{"/Vehicle:A|", "/Vehicle:A#1|"}, false, {},
			{"0 0 0", "10 0 0"}, {Vector(10, 0, 0), Vector(20, 0, 0)});
		passed += Check("moved_copy", {"/Vehicle:A|", "/Vehicle:A#1|"}, {"Prefabs/A1.et", "Prefabs/A2.et"},
			{"/Vehicle:A|", "/Vehicle:A#1|"}, true, {"Prefabs/A1.et", "Prefabs/A2.et"},
			{"0 0 0", "10 0 0"}, {Vector(5, 0, 0), Vector(10, 0, 0)});
		// Children of swapped copies take their parents' numbers with them.
		passed += Check("swapped_parents", {"/Vehicle:T|", "/Vehicle:T#1|", "/Vehicle:T/Vehicle:C|", "/Vehicle:T#1/Vehicle:C|"},
			{"Prefabs/T1.et", "Prefabs/T2.et", "Prefabs/C1.et", "Prefabs/C2.et"},
			{"/Vehicle:T|", "/Vehicle:T#1|", "/Vehicle:T/Vehicle:C|", "/Vehicle:T#1/Vehicle:C|"},
			true, {"Prefabs/T2.et", "Prefabs/T1.et", "Prefabs/C2.et", "Prefabs/C1.et"},
			{"0 0 0", "10 0 0", "0 2 0", "10 2 0"}, {Vector(10, 0, 0), Vector(0, 0, 0), Vector(10, 2, 0), Vector(0, 2, 0)});
		PrintFormat("MS_SNAPSHOT_PAIRING_TEST event=complete passed=%1 total=14", passed);
		return passed == 14;
	}

	protected static int Check(string name, array<string> savedKeys, array<ResourceName> savedPrefabs,
		array<string> currentKeys, bool expectedResult, array<ResourceName> expectedPrefabs,
		array<string> savedPositions = null, array<vector> currentPositions = null)
	{
		MS_ArenaContentSnapshot snapshot = new MS_ArenaContentSnapshot();
		snapshot.m_aKeys = savedKeys;
		snapshot.m_aPrefabs = savedPrefabs;
		snapshot.m_aPositions = savedPositions;
		array<ref MS_ArenaContentSourceEntry> entries = {};
		foreach (int entryIndex, string key : currentKeys)
		{
			MS_ArenaContentSourceEntry entry = new MS_ArenaContentSourceEntry();
			entry.m_sKey = key;
			if (currentPositions)
				entry.m_vCopyPosition = currentPositions[entryIndex];
			entries.Insert(entry);
		}
		// Include a prior result to catch failures that leak stale/partial pairs.
		array<ResourceName> actual = {"Prefabs/Previous.et"};
		bool passed = snapshot.ResolvePrefabs(entries, actual) == expectedResult;
		passed = passed && actual.Count() == expectedPrefabs.Count();
		if (passed)
			foreach (int index, ResourceName prefab : expectedPrefabs)
				passed = passed && actual[index] == prefab;
		if (!passed)
			PrintFormat("MS_SNAPSHOT_PAIRING_TEST case=%1 passed=0", name, level: LogLevel.ERROR);
		return passed;
	}
}
