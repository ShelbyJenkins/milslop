#ifdef WORKBENCH
// Plain log files preserve evidence without registering or reloading resources.
class MS_ArenaSnapshotLog
{
	protected ref FileHandle m_File;
	protected string m_sRun;
	protected int m_iStarted;

	void MS_ArenaSnapshotLog(string operation, WorldEditorAPI api, IEntitySource arena)
	{
		m_sRun = Workbench.GenerateGloballyUniqueID64();
		m_iStarted = System.GetTickCount();
		string path = "$logs:ms_snapshot_" + operation + "_" + m_sRun + ".log";
		m_File = FileIO.OpenFile(path, FileMode.WRITE);
		string world, name;
		if (api) api.GetWorldPath(world);
		if (arena) name = arena.GetName();
		Write(string.Format("event=begin operation=%1 arena=%2 world=%3 details=%4", operation, name, world, path), true);
		if (!m_File)
			Print("MS_ARENA_SNAPSHOT run=" + m_sRun + " event=log_unavailable details_fallback=console", LogLevel.WARNING);
	}

	void Write(string message, bool console = false)
	{
		string line = "MS_ARENA_SNAPSHOT run=" + m_sRun + " " + message;
		if (m_File) m_File.WriteLine(line);
		if (console || !m_File) Print(line);
	}

	void Finish(bool success, string reason)
	{
		Write(string.Format("event=end success=%1 elapsedMs=%2 reason=%3", success, System.GetTickCount(m_iStarted), reason));
		if (m_File) m_File.Close();
		m_File = null;
	}
}
#endif
