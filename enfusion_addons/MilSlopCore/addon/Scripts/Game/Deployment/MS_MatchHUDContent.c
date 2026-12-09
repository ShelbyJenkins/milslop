// Optional content in the shared match card. Warm-up uses only the clock.
class MS_MatchHUDContent
{
	bool Bind(Widget root) { return true; }
	bool IsReady() { return true; }
	int GetMetadataRevision() { return 0; }
	void Refresh(int sequence) {}
	float GetWidth() { return 0; }
	void SetGeometry(float width, float height, bool preparing) {}
	// Extra lower corners are hidden only by an opaque score row.
	bool CoversTimerBackdropOverflow() { return false; }
	// Content without an opaque background of its own sits on the clock's
	// translucent backdrop, which then fills the card.
	bool ExtendsTimerBackdrop() { return false; }
	void Clear() {}
}
