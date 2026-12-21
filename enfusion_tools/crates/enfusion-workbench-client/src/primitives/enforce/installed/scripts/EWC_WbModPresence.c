/**
 * EWC_WbModPresence.c - Aggregate standalone editor presence query.
 *
 * Every field is observational. An absent module is a successful response
 * with the corresponding field set to false.
 */

class EWC_WbModPresenceRequest : JsonApiStruct
{
}

class EWC_WbModPresenceResponse : JsonApiStruct
{
	string status;
	bool animationEditor;
	bool audioEditor;
	bool behaviorEditor;
	bool particleEditor;
	bool procAnimEditor;
	bool scriptEditor;
	bool stringEditor;
	bool worldEditor;

	void EWC_WbModPresenceResponse()
	{
		RegV("status");
		RegV("animationEditor");
		RegV("audioEditor");
		RegV("behaviorEditor");
		RegV("particleEditor");
		RegV("procAnimEditor");
		RegV("scriptEditor");
		RegV("stringEditor");
		RegV("worldEditor");
	}
}

class EWC_WbModPresence : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_WbModPresenceRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WbModPresenceResponse resp = new EWC_WbModPresenceResponse();
		resp.status = "ok";

		AnimEditor animationEditor = Workbench.GetModule(AnimEditor);
		AudioEditor audioEditor = Workbench.GetModule(AudioEditor);
		BehaviorEditor behaviorEditor = Workbench.GetModule(BehaviorEditor);
		ParticleEditor particleEditor = Workbench.GetModule(ParticleEditor);
		ProcAnimEditor procAnimEditor = Workbench.GetModule(ProcAnimEditor);
		ScriptEditor scriptEditor = Workbench.GetModule(ScriptEditor);
		LocalizationEditor stringEditor = Workbench.GetModule(LocalizationEditor);
		WorldEditor worldEditor = Workbench.GetModule(WorldEditor);

		resp.animationEditor = animationEditor != null;
		resp.audioEditor = audioEditor != null;
		resp.behaviorEditor = behaviorEditor != null;
		resp.particleEditor = particleEditor != null;
		resp.procAnimEditor = procAnimEditor != null;
		resp.scriptEditor = scriptEditor != null;
		resp.stringEditor = stringEditor != null;
		resp.worldEditor = worldEditor != null;

		return resp;
	}
}
