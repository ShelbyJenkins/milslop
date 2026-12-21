modded class ArmaReforgerScripted
{
	override bool OnGameStart()
	{
		if (!super.OnGameStart())
			return false;

		string launch;
		if (System.GetCLIParam("ductLaunchId", launch))
		{
			string path = "$logs:duct-script-" + launch + ".txt";
			GetCallqueue().CallLater(DuctExecuteScript, 100, true, path);
		}
		return true;
	}

	override void OnGameEnd()
	{
		GetCallqueue().Remove(DuctExecuteScript);
		super.OnGameEnd();
	}

	protected static void DuctExecuteScript(string path)
	{
		const int TOKEN_LENGTH = 36;
		if (!FileIO.FileExists(path))
			return;

		FileHandle request = FileIO.OpenFile(path, FileMode.READ);
		if (!request)
			return;

		string payload;
		int size = request.GetLength();
		int read;
		if (size > TOKEN_LENGTH && size <= TOKEN_LENGTH + 65536)
			read = request.Read(payload, size);

		request.Close();
		// Deletion claims the request. The sender may have withdrawn it on timeout.
		if (!FileIO.DeleteFile(path) || read == 0 || read != size)
			return;

		string tag = "DuctScript " + payload.Substring(0, TOKEN_LENGTH) + " ";
		Print(tag + "begin");
		string code = "void DuctRun() { " + payload.Substring(TOKEN_LENGTH, size - TOKEN_LENGTH) + "\n}";
		string diagnostic;
		int line;
		ScriptModule compiled = ScriptModule.CompileScript(GetGame().GetScriptModule(), code, diagnostic, line);
		if (!compiled)
		{
			PrintFormat("Line %1: %2", line + 1, diagnostic);
			Print(tag + "compile_error");
			return;
		}

		if (compiled.Call(null, "DuctRun", false, null))
			Print(tag + "executed");
		else
			Print(tag + "runtime_error");
	}
}
