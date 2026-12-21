enum EWC_ModTypeErr
{
	NONE = 0,
	EMPTY_NAME = 1,
	UNKNOWN_TYPE = 2,
	NOT_WORKBENCH_MODULE = 3,
	NOT_STANDALONE_EDITOR = 4,
}

class EWC_ModType
{
	static EWC_ModTypeErr Resolve(
		string moduleName,
		out typename moduleType
	)
	{
		if (moduleName.IsEmpty())
			return EWC_ModTypeErr.EMPTY_NAME;

		moduleType = moduleName.ToType();
		if (!moduleType)
			return EWC_ModTypeErr.UNKNOWN_TYPE;

		if (!moduleType.IsInherited(WBModuleDef))
			return EWC_ModTypeErr.NOT_WORKBENCH_MODULE;

		if (moduleType != AnimEditor
			&& moduleType != AudioEditor
			&& moduleType != BehaviorEditor
			&& moduleType != LocalizationEditor
			&& moduleType != ParticleEditor
			&& moduleType != ProcAnimEditor
			&& moduleType != ScriptEditor
			&& moduleType != WorldEditor)
			return EWC_ModTypeErr.NOT_STANDALONE_EDITOR;

		return EWC_ModTypeErr.NONE;
	}
}
