/**
 * EWC_AcceptanceFixture.c - One-shot repository acceptance controls.
 *
 * This raw helper endpoint is not exposed by the public client surface. Disposable
 * live harnesses use it to make a real Workbench-owned dialog appear at an
 * exact operation boundary. A consuming handler clears the armed state before
 * opening the dialog, so transport loss cannot replay the behavior.
 */

class EWC_AcceptanceState
{
	protected static string s_Mode;
	protected static string s_Token;

	static bool Arm(string mode, string token, out string message)
	{
		if (token == "")
		{
			message = "token is required";
			return false;
		}

		if (mode != "open-native-modal" && mode != "save-native-modal" && mode != "quit-native-modal-remain-running")
		{
			message = "unknown acceptance mode";
			return false;
		}

		s_Mode = mode;
		s_Token = token;
		message = "acceptance behavior armed";
		return true;
	}

	static bool Consume(string mode, out string token)
	{
		if (s_Mode != mode)
			return false;

		token = s_Token;
		s_Mode = "";
		s_Token = "";
		return true;
	}

	static void Clear()
	{
		s_Mode = "";
		s_Token = "";
	}

	static string Mode()
	{
		return s_Mode;
	}

	static string Token()
	{
		return s_Token;
	}
}

class EWC_AcceptanceFixtureRequest : JsonApiStruct
{
	string action;
	string mode;
	string token;

	void EWC_AcceptanceFixtureRequest()
	{
		RegV("action");
		RegV("mode");
		RegV("token");
	}
}

class EWC_AcceptanceFixtureResponse : JsonApiStruct
{
	string status;
	string message;
	string mode;
	string token;
	bool armed;

	void EWC_AcceptanceFixtureResponse()
	{
		RegV("status");
		RegV("message");
		RegV("mode");
		RegV("token");
		RegV("armed");
	}
}

class EWC_AcceptanceFixture : NetApiHandler
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_AcceptanceFixtureRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_AcceptanceFixtureRequest req = EWC_AcceptanceFixtureRequest.Cast(request);
		EWC_AcceptanceFixtureResponse resp = new EWC_AcceptanceFixtureResponse();

		if (req.action == "arm")
		{
			if (!EWC_AcceptanceState.Arm(req.mode, req.token, resp.message))
			{
				resp.status = "error";
				return resp;
			}
		}
		else if (req.action == "clear")
		{
			EWC_AcceptanceState.Clear();
			resp.message = "acceptance behavior cleared";
		}
		else if (req.action != "status")
		{
			resp.status = "error";
			resp.message = "unknown acceptance action";
			return resp;
		}

		resp.status = "ok";
		resp.mode = EWC_AcceptanceState.Mode();
		resp.token = EWC_AcceptanceState.Token();
		resp.armed = resp.mode != "";
		return resp;
	}
}
