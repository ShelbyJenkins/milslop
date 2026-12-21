class EWC_CameraRequest : JsonApiStruct
{
	string action;
	string token;
	ref array<float> position;
	ref array<float> target;
	float vertical_fov_deg;
	bool hide_visualizers;

	void EWC_CameraRequest()
	{
		RegV("action");
		RegV("token");
		RegV("position");
		RegV("target");
		RegV("vertical_fov_deg");
		RegV("hide_visualizers");
	}
}

class EWC_CameraState : JsonApiStruct
{
	ref array<float> position, forward, up;
	float vertical_fov_deg;

	void EWC_CameraState()
	{
		RegV("position");
		RegV("forward");
		RegV("up");
		RegV("vertical_fov_deg");
	}
}

class EWC_CameraResponse : EWC_Response
{
	ref EWC_CameraState camera;

	void Observe(EWC_CameraState state)
	{
		camera = state;
		RegV("camera");
	}
}

class EWC_View
{
	BaseWorld world;
	int slot;
	vector matrix[4];
	float fov;

	static ref EWC_View Read(WorldEditorAPI api)
	{
		if (!api || api.GetScreenWidth() < 1 || api.GetScreenHeight() < 4)
			return null;
		EWC_View view = new EWC_View();
		view.world = api.GetWorld();
		Game game = GetGame();
		if (game && game.InPlayMode())
			view.world = game.GetWorld();
		if (!view.world)
			return null;
		view.slot = view.world.GetCurrentCameraId();
		if (view.slot < 0)
			return null;
		view.world.GetCamera(view.slot, view.matrix);
		int w = api.GetScreenWidth(), h = api.GetScreenHeight();
		int offset = h / 4;
		vector top, bottom;
		view.world.ProjectViewportToWorld(w / 2, h / 2 - offset, view.slot, w, h, top);
		view.world.ProjectViewportToWorld(w / 2, h / 2 + offset, view.slot, w, h, bottom);
		top.Normalize();
		bottom.Normalize();
		// The native camera exposes projection rays but no vertical FOV getter.
		view.fov = 2 * Math.Atan2((top - bottom).Length(), (top + bottom).Length() * (2.0 * offset / h)) * Math.RAD2DEG;
		if (!(view.fov > 0 && view.fov < 180))
			return null;
		return view;
	}

	ref EWC_CameraState State()
	{
		EWC_CameraState state = new EWC_CameraState();
		vector p = matrix[3], d = matrix[2], u = matrix[1];
		state.position = {p[0], p[1], p[2]};
		state.forward = {d[0], d[1], d[2]};
		state.up = {u[0], u[1], u[2]};
		state.vertical_fov_deg = fov;
		return state;
	}

	bool Matches(EWC_View other, bool includeRoll = false)
	{
		if (!other || other.world != world || other.slot != slot || Math.AbsFloat(other.fov - fov) > 0.02)
			return false;
		// The editor retains its heading at the poles. Only restoration specifies roll.
		return vector.Distance(other.matrix[3], matrix[3]) <= 0.001
			&& vector.Distance(other.matrix[2], matrix[2]) <= 0.001
			&& (!includeRoll || vector.Distance(other.matrix[1], matrix[1]) <= 0.001);
	}

	void Apply(WorldEditorAPI api)
	{
		vector direction = matrix[2];
		if (Math.AbsFloat(direction[1]) > 0.99)
		{
			// SetCamera retains the previous heading for a nearly vertical direction.
			vector right = matrix[0];
			api.SetCamera(matrix[3], Vector(-right[2], 0, right[0]));
		}
		api.SetCamera(matrix[3], direction);
		world.SetCameraEx(slot, matrix);
		world.SetCameraVerticalFOV(slot, fov);
	}
}

class EWC_Camera : NetApiHandler
{
	protected static string s_Token;
	protected static string s_RestoredToken;
	protected static bool s_Active;
	protected static bool s_HidVisualizers;
	protected static ref EWC_View s_Original, s_Expected;
	protected static ref EWC_RenderedFrame s_Frame;

	static bool OwnsView(string token, EWC_View observed)
	{
		return s_Active && s_Token == token && s_Expected && s_Expected.Matches(observed);
	}

	override JsonApiStruct GetRequest() { return new EWC_CameraRequest(); }

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_CameraRequest req = EWC_CameraRequest.Cast(request);
		EWC_CameraResponse resp = new EWC_CameraResponse();
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor)
			api = editor.GetApi();
		EWC_View observed = EWC_View.Read(api);
		if (req.action == "restore" && (!s_Original || req.token != s_Token))
		{
			resp.status = "missing";
			if (!req.token.IsEmpty() && req.token == s_RestoredToken)
				resp.status = "restored";
			return resp;
		}
		// Visualizers belong to the editor even if the active camera changed.
		if (req.action == "restore" && s_HidVisualizers)
		{
			if (!api || !api.IsEditMode() || !ToggleVisualizers(editor))
			{
				resp.message = "World Editor refused to restore visualizers";
				return resp;
			}
			// A retry after a lost reply must not toggle them again.
			s_HidVisualizers = false;
		}
		if (!observed)
			resp.message = "A rendering perspective viewport with an open world is required";
		else if (req.action == "get")
			resp.Observe(observed.State());
		else if (GetGame().InPlayMode() || !api.IsEditMode())
			resp.message = "Camera placement requires World Editor edit mode";
		else if (req.action == "place")
			resp.message = Place(req, editor, observed);
		else if (req.token.IsEmpty() || req.token != s_Token || !s_Original)
			resp.message = "Camera operation no longer owns this view";
		else if (observed.world != s_Original.world || observed.slot != s_Original.slot)
			resp.message = "World or active camera changed during camera operation";
		else if (req.action == "restore")
		{
			s_Active = true;
			if (s_Expected != s_Original || !s_Original.Matches(observed, true))
				s_Original.Apply(api);
			s_Expected = s_Original;
			s_Frame = new EWC_RenderedFrame();
			s_Frame.Request();
		}
		else if (req.action == "finish" && s_HidVisualizers)
			resp.message = "A view with hidden visualizers must be restored";
		else if (req.action == "settled" || req.action == "finish" || req.action == "finish_restore")
		{
			if (!s_Frame.ready && System.GetTickCount() - s_Frame.requestedAt > 4000)
				resp.message = "The renderer did not acknowledge the camera change";
			else if (!s_Frame.ready)
				resp.status = "pending";
			else if (!s_Expected.Matches(observed, req.action == "finish_restore"))
				resp.message = string.Format("Rendered camera differs from requested view. Position %1 / %2, forward %3 / %4, up %5 / %6, vertical FOV %7 / %8", observed.matrix[3], s_Expected.matrix[3], observed.matrix[2], s_Expected.matrix[2], observed.matrix[1], s_Expected.matrix[1], observed.fov, s_Expected.fov);
			else
			{
				resp.Observe(observed.State());
				if (req.action == "finish_restore")
				{
					s_RestoredToken = req.token;
					Clear();
				}
				else if (req.action == "finish")
					s_Active = false; // Keep the original until the next placement in case the reply is lost.
			}
		}
		else
			resp.message = "Unknown camera operation";
		if (resp.status.IsEmpty() && resp.message.IsEmpty())
			resp.status = "ok";
		// A lost world or slot must never be restored onto its replacement.
		if ((req.action == "restore" || req.action == "finish_restore") && req.token == s_Token && observed && s_Original && (observed.world != s_Original.world || observed.slot != s_Original.slot))
			Clear();
		return resp;
	}

	protected string Place(EWC_CameraRequest req, WorldEditor editor, EWC_View observed)
	{
		if (req.token.IsEmpty() || s_Active)
			return "A camera operation is already active or its token is missing";
		if (!req.target && req.hide_visualizers)
			return Begin(req, editor, observed, observed);
		if (!req.target || req.target.Count() != 3 || (req.position && req.position.Count() != 3))
			return "Camera coordinates require three components";
		vector position = observed.matrix[3];
		if (req.position)
			position = Vector(req.position[0], req.position[1], req.position[2]);
		vector direction = Vector(req.target[0], req.target[1], req.target[2]) - position;
		if (!(direction.Length() > 0))
			return "Camera position and target must differ";
		direction.Normalize();
		if (!(direction.Length() > 0.99 && direction.Length() < 1.01))
			return "Camera direction cannot be represented";
		EWC_View desired = new EWC_View();
		desired.world = observed.world;
		desired.slot = observed.slot;
		desired.fov = observed.fov;
		if (req.vertical_fov_deg != 0)
		{
			if (!(req.vertical_fov_deg >= 1 && req.vertical_fov_deg <= 179))
				return "Vertical field of view must be between 1 and 179 degrees";
			desired.fov = req.vertical_fov_deg;
		}
		vector up = vector.Up;
		if (Math.AbsFloat(vector.Dot(direction, up)) > 0.99999)
			up = vector.Forward;
		Math3D.DirectionAndUpMatrix(direction, up, desired.matrix);
		desired.matrix[3] = position;
		return Begin(req, editor, observed, desired);
	}

	protected bool ToggleVisualizers(WorldEditor editor)
	{
		array<string> menu = {"View", "Toggle Visualizers"};
		return editor.ExecuteAction(menu, true);
	}

	protected string Begin(EWC_CameraRequest req, WorldEditor editor, EWC_View observed, EWC_View desired)
	{
		if (req.hide_visualizers && !ToggleVisualizers(editor))
			return "World Editor refused to hide visualizers";
		s_HidVisualizers = req.hide_visualizers;
		s_Token = req.token;
		s_Active = true;
		s_Original = observed;
		s_Expected = desired;
		if (desired != observed)
			desired.Apply(editor.GetApi());
		s_Frame = new EWC_RenderedFrame();
		s_Frame.Request();
		return string.Empty;
	}

	protected static void Clear()
	{
		s_Token = string.Empty;
		s_Active = false;
		s_HidVisualizers = false;
		s_Original = null;
		s_Expected = null;
		s_Frame = null;
	}
}

// The simulation frame counter is stationary in edit mode. A one-pixel
// readback acknowledges a drawn frame without writing an image.
class EWC_RenderedFrame
{
	bool ready;
	int requestedAt;

	void Request()
	{
		requestedAt = System.GetTickCount();
		System.MakeScreenshotRawData(OnFrame, 0, 0, 1, 1, 1, 1);
	}

	void OnFrame(PixelRawData data, int width, int height, int stride)
	{
		ready = data && width == 1 && height == 1;
	}
}
