#pragma once

#include <zwidget/core/widget.h>
#include <string>

class TextLabel;

// raze-duke3d: small window with a progress bar, shown before the game's own
// window opens. The caller keeps it alive and calls DisplayWindow::ProcessEvents.
class DownloadWindow : public Widget
{
public:
	DownloadWindow();

	// percent: 0 to 100, or -1 if unknown (the bar stays empty)
	void SetProgress(const std::string& status, const std::string& detail, int percent);
	bool Closed() const { return closed; }

protected:
	void OnClose() override { closed = true; }
	void OnGeometryChanged() override;
	void OnPaint(Canvas* canvas) override;

private:
	Rect BarArea();

	TextLabel* StatusLabel = nullptr;
	TextLabel* DetailLabel = nullptr;
	TextLabel* HintLabel = nullptr;
	std::string status, detail;
	int percent = -1;
	bool closed = false;
};
