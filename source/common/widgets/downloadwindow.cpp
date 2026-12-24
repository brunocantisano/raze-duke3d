#include "downloadwindow.h"
#include "version.h"
#include <zwidget/core/canvas.h>
#include <zwidget/widgets/textlabel/textlabel.h>

DownloadWindow::DownloadWindow() : Widget(nullptr, WidgetType::Window)
{
	SetWindowBackground(Colorf::fromRgba8(51, 51, 51));
	SetWindowBorderColor(Colorf::fromRgba8(51, 51, 51));
	SetWindowCaptionColor(Colorf::fromRgba8(33, 33, 33));
	SetWindowCaptionTextColor(Colorf::fromRgba8(226, 223, 219));
	SetWindowTitle(GAMENAME);

	StatusLabel = new TextLabel(this);
	DetailLabel = new TextLabel(this);
	HintLabel = new TextLabel(this);
	for (auto label : { StatusLabel, DetailLabel, HintLabel }) label->SetTextAlignment(TextLabelAlignment::Center);
	HintLabel->SetText("O jogo abre sozinho em seguida.");

	Size screenSize = GetScreenSize();
	double windowWidth = 440.0, windowHeight = 190.0;
	SetFrameGeometry((screenSize.width - windowWidth) * 0.5, (screenSize.height - windowHeight) * 0.5, windowWidth, windowHeight);
}

void DownloadWindow::SetProgress(const std::string& newstatus, const std::string& newdetail, int newpercent)
{
	if (newstatus == status && newdetail == detail && newpercent == percent) return;
	status = newstatus;
	detail = newdetail;
	percent = newpercent;
	StatusLabel->SetText(status);
	DetailLabel->SetText(detail);
	Update();
}

Rect DownloadWindow::BarArea()
{
	return Rect::xywh(20.0, 20.0 + StatusLabel->GetPreferredHeight() + 10.0, GetWidth() - 40.0, 22.0);
}

void DownloadWindow::OnGeometryChanged()
{
	double w = GetWidth() - 10.0;
	StatusLabel->SetFrameGeometry(Rect::xywh(5.0, 20.0, w, StatusLabel->GetPreferredHeight()));
	double y = BarArea().bottom() + 10.0;
	DetailLabel->SetFrameGeometry(Rect::xywh(5.0, y, w, DetailLabel->GetPreferredHeight()));
	y += DetailLabel->GetPreferredHeight() + 6.0;
	HintLabel->SetFrameGeometry(Rect::xywh(5.0, y, w, HintLabel->GetPreferredHeight()));
}

void DownloadWindow::OnPaint(Canvas* canvas)
{
	Rect bar = BarArea();
	canvas->fillRect(bar, Colorf::fromRgba8(33, 33, 33));
	if (percent > 0) canvas->fillRect(Rect::xywh(bar.x, bar.y, bar.width * percent / 100.0, bar.height), Colorf::fromRgba8(214, 118, 28));
}
