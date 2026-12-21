class EWC_ScreenshotResponse : EWC_CameraResponse
{
	ref EWC_WorldGrid world_grid;
}

class EWC_ScreenshotRequest : JsonApiStruct
{
	string stage;
	string camera_token;
	string id;
	int port;
	int words_per_chunk;
	int pixels;
	bool world_grid;
	protected ref EWC_ScreenshotTransfer m_Upload;

	void EWC_ScreenshotRequest()
	{
		RegV("stage");
		RegV("camera_token");
		RegV("id");
		RegV("port");
		RegV("words_per_chunk");
		RegV("pixels");
		RegV("world_grid");
	}

	string Start(EWC_ScreenshotResponse resp)
	{
		if (!stage.StartsWith("wb-shot-") || stage.Length() > 64 || stage.Contains("/") || stage.Contains("\\") || stage.Contains(":") || stage.Contains("."))
			return "Invalid screenshot staging directory";
		if (pixels < 1 || pixels > 8294400 || port < 1 || port > 65535 || words_per_chunk < 1 || words_per_chunk > 65536 || id.IsEmpty())
			return "Invalid screenshot transfer parameters";
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (!editor || !editor.GetApi())
			return "A rendering Workbench viewport is required";
		WorldEditorAPI api = editor.GetApi();
		EWC_View observed = EWC_View.Read(api);
		if (!observed || (!camera_token.IsEmpty() && !EWC_Camera.OwnsView(camera_token, observed)))
			return "The requested camera is unavailable at capture";
		int w = api.GetScreenWidth();
		int h = api.GetScreenHeight();
		if (w < 1 || h < 1)
			return "A rendering Workbench viewport is required";
		float budget = pixels;
		float scale = Math.Min(1.0, Math.Sqrt((budget / w) / h));
		int width = Math.Clamp(Math.Floor(w * scale), 1, Math.Min(w, pixels));
		int height = Math.Clamp(Math.Floor(h * scale), 1, Math.Min(h, pixels / width));
		resp.Observe(observed.State());
		if (world_grid)
		{
			resp.world_grid = new EWC_WorldGrid(observed, api, w, h);
			resp.RegV("world_grid");
		}
		System.MakeScreenshotRawData(OnScreenshot, 0, 0, w, h, width, height);
		return string.Empty;
	}

	void OnScreenshot(PixelRawData data, int width, int height, int stride)
	{
		string path = "$profile:" + stage + "/capture.png";
		if (data && width > 0 && height > 0 && stride >= width * 4 && Workbench.SavePixelRawData(path, data, width, height, stride))
			m_Upload = EWC_ScreenshotTransfer.SendTemporaryFile(port, id, words_per_chunk, path);
		if (!m_Upload)
			m_Upload = EWC_ScreenshotTransfer.ReportFailure(port, id, words_per_chunk, "Workbench failed to produce or open the screenshot PNG");
	}
}

class EWC_Screenshot : NetApiHandler
{
	protected static ref EWC_ScreenshotRequest s_Current;

	override JsonApiStruct GetRequest()
	{
		return new EWC_ScreenshotRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_ScreenshotResponse resp = new EWC_ScreenshotResponse();
		EWC_ScreenshotRequest capture = EWC_ScreenshotRequest.Cast(request);
		resp.message = capture.Start(resp);
		if (resp.message.IsEmpty())
		{
			s_Current = capture;
			resp.status = "ok";
		}
		return resp;
	}
}
