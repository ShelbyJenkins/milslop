class EWC_WorldQueryTraceRequest : JsonApiStruct
{
	ref array<float> start;
	ref array<float> end;
	string shape;
	float radius;
	ref array<float> mins;
	ref array<float> maxs;
	bool entities;
	bool terrain;
	bool ocean;
	int targetLayers;

	void EWC_WorldQueryTraceRequest()
	{
		RegV("start");
		RegV("end");
		RegV("shape");
		RegV("radius");
		RegV("mins");
		RegV("maxs");
		RegV("entities");
		RegV("terrain");
		RegV("ocean");
		RegV("targetLayers");
	}

	TraceParam Parameters()
	{
		TraceParam p;
		if (shape == "sphere")
		{
			TraceSphere sphere = new TraceSphere();
			sphere.Radius = radius;
			p = sphere;
		}
		else if (shape == "box")
		{
			TraceBox box = new TraceBox();
			box.Mins = Vector(mins[0], mins[1], mins[2]);
			box.Maxs = Vector(maxs[0], maxs[1], maxs[2]);
			p = box;
		}
		else
			p = new TraceParam();
		p.Start = Vector(start[0], start[1], start[2]);
		p.End = Vector(end[0], end[1], end[2]);
		if (entities)
			p.Flags |= TraceFlags.ENTS;
		if (terrain)
			p.Flags |= TraceFlags.WORLD;
		if (ocean)
			p.Flags |= TraceFlags.OCEAN;
		p.TargetLayers = targetLayers;
		return p;
	}
}

class EWC_TraceHit : JsonApiStruct
{
	ref array<float> position;
	ref array<float> normal;
	float distance;
	string entityId;
	string className;
	string colliderName;
	string material;

	void EWC_TraceHit()
	{
		RegV("position");
		RegV("normal");
		RegV("distance");
		RegV("colliderName");
		RegV("material");
	}

	void ReadEntity(WorldEditorAPI api, IEntity entity)
	{
		if (!entity)
			return;
		className = entity.Type().ToString();
		RegV("className");
		IEntitySource source = api.EntityToSource(entity);
		if (source)
		{
			entityId = source.GetID().ToString();
			RegV("entityId");
		}
	}
}

class EWC_WorldQueryTraceResponse : EWC_WorldEditResponse
{
	float fraction;
	ref EWC_TraceHit hit;

	void EWC_WorldQueryTraceResponse()
	{
		RegV("fraction");
	}

	//! Packing a registered object that is unset logs a warning.
	void SetHit(EWC_TraceHit traceHit)
	{
		hit = traceHit;
		RegV("hit");
	}
}

class EWC_WorldQueryTrace : EWC_WorldRead
{
	override JsonApiStruct GetRequest()
	{
		return new EWC_WorldQueryTraceRequest();
	}

	override JsonApiStruct GetResponse(JsonApiStruct request)
	{
		EWC_WorldQueryTraceResponse resp = new EWC_WorldQueryTraceResponse();
		WorldEditorAPI api = ReadApiOutsidePlay(resp);
		if (!api)
			return resp;
		EWC_WorldQueryTraceRequest req = EWC_WorldQueryTraceRequest.Cast(request);
		TraceParam p = req.Parameters();
		resp.fraction = api.GetWorld().TraceMove(p);
		if (resp.fraction < 1)
		{
			EWC_TraceHit hit = new EWC_TraceHit();
			vector position = p.Start + (p.End - p.Start) * resp.fraction;
			hit.position = {position[0], position[1], position[2]};
			hit.normal = {p.TraceNorm[0], p.TraceNorm[1], p.TraceNorm[2]};
			hit.distance = vector.Distance(p.Start, position);
			hit.ReadEntity(api, p.TraceEnt);
			hit.colliderName = p.ColliderName;
			hit.material = p.TraceMaterial;
			resp.SetHit(hit);
		}
		resp.status = "ok";
		return resp;
	}
}
