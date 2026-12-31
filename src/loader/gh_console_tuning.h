// Console utilities. Use the same player/account navigation as the bindings editor.
#pragma once

static void LuiGraphicsSettings(const std::vector<LauncherItem>& games)
{
    static constexpr const wchar_t* labels[]{L"Game settings",L"Automatic",L"Performance",L"Balanced",L"Quality",L"Compact"};
    static constexpr const wchar_t* detail[]{L"Original launch options",L"Match guest display, up to 1080p",
                                            L"1280 × 720",L"1600 × 900",L"1920 × 1080"};
    static constexpr const wchar_t* mesaDetail[]{L"Original window size", L"Native display resolution",
                                                L"384 × 216", L"640 × 360", L"960 × 540", L"480 × 270 (previous default)"};
    LuiBindingContext context;
    std::vector<LuiBindingRow> rows;
    std::unordered_set<unsigned> seen;
    for (const auto& game : games) {
        if (!game.app || game.kind==LauncherItem::kPlaceholder || game.display.empty() ||
            (game.source && !strcmp(game.source,"custom"))) continue;
        const auto* title=LuiSteamInstallTitle(game.app);
        if (!title || title->graphicsEngine.empty() || !seen.insert(game.app).second) continue;
        rows.push_back({game.display,L"", &game,LuiBindingMediaAvailable(game) ? game.app : 0});
    }
    int selected=0;
    for (;;) {
        context.game=nullptr;
        for (auto& row : rows) row.value=labels[int(GhGraphicsChoice(row.game->app))];
        selected=LuiBindingChoice(context,L"Game graphics",rows.empty()
            ? L"No supported Steam games in this library."
            : L"Choose a game to set its launch resolution.",rows,selected);
        if (selected<0) return;
        context.game=rows[selected].game;
        const auto& title=*LuiSteamInstallTitle(context.game->app);
        const bool mesa=title.graphicsEngine=="mesa2d";
        const bool automatic=mesa || GhAutomaticGraphics(title);
        std::vector<LuiBindingRow> options;
        std::vector<int> ids;
        for (int i=0;i<(mesa ? 6 : 5);++i) {
            if (i==1 && !automatic) continue;
            options.push_back({labels[i],mesa ? mesaDetail[i] : detail[i]});
            ids.push_back(i);
        }
        std::wstring status=L"Applies on next launch. Explicit launch sizes take priority.";
        for (;;) {
            const int old=int(GhGraphicsChoice(title.steamAppId));
            auto it=std::find(ids.begin(),ids.end(),old);
            const int choice=LuiBindingChoice(context,L"Graphics preset",status,options,
                it==ids.end() ? 0 : int(it-ids.begin()));
            if (choice<0) break;
            const int id=ids[choice];
            if (ghrepo::WriteFileAtomic(GhGraphicsPath(title.steamAppId),ghtune::ids[id])) {
                status=std::wstring(labels[id])+L" saved for the next launch.";
            } else status=L"Could not save. Check console storage and try again.";
        }
    }
}

static void LuiDrawStick(D2D1_RECT_F rect,const wchar_t* label,int x,int y,int threshold,bool connected)
{
    auto point=D2D1::Point2F((rect.left+rect.right)*.5f,(rect.top+rect.bottom)*.5f);
    const float radius=(std::min)(GhUiW(rect),GhUiH(rect))*.31f;
    auto* dc=g_lui.dc.get();
    auto* edge=GhUiBrush(GH_ROLE_EDGE);
    auto* accent=GhUiBrush(GH_ROLE_ACCENT);
    if (edge) {
        dc->DrawEllipse(D2D1::Ellipse(point,radius,radius),edge,2.f);
        dc->DrawLine(D2D1::Point2F(point.x-radius,point.y),D2D1::Point2F(point.x+radius,point.y),edge);
        dc->DrawLine(D2D1::Point2F(point.x,point.y-radius),D2D1::Point2F(point.x,point.y+radius),edge);
    }
    if (accent && connected) {
        const float ring=radius*threshold/32767.f;
        if (ring>0) dc->DrawEllipse(D2D1::Ellipse(point,ring,ring),accent,2.f);
        const float norm=(std::max)(32767.f,std::hypot(float(x),float(y)));
        auto tip=D2D1::Point2F(point.x+radius*x/norm,point.y-radius*y/norm);
        const float dot=(std::max)(3.f,4.f*g_ghUi.textScale);
        dc->FillEllipse(D2D1::Ellipse(tip,dot,dot),accent);
    }
    GhUiTextDraw(label,GH_TYPE_ITEM,rect,GH_ROLE_TEXT_ON_BG,DWRITE_TEXT_ALIGNMENT_CENTER,DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    const auto percent=[](int n){return int(std::lround(n*100./32767));};
    const auto values=connected ? L"X "+std::to_wstring(percent(x))+L"%   Y "+std::to_wstring(percent(y))+L"%" : L"Disconnected";
    GhUiTextDraw(values.c_str(),GH_TYPE_SMALL,rect,GH_ROLE_TEXT_DIM_ON_BG,DWRITE_TEXT_ALIGNMENT_CENTER,DWRITE_PARAGRAPH_ALIGNMENT_FAR);
}

static bool LuiMeasureSticks(ghtune::Deadzones& result)
{
    ghtune::Calibration calibration;
    ghinput::MenuController nav;
    for (;;) {
        const auto key=LuiMenuPressed(nav);
        if (key&XINPUT_GAMEPAD_B) return false;
        ghtune::Sample sample;
        { std::lock_guard lock(g_padMutex); sample=g_calibrationPad; }
        const auto now=GetTickCount64();
        const bool fresh=sample.connected && now>=sample.at && now-sample.at<=350;
        calibration.Tick(sample,now);
        using ghtune::Stage;
        if (!fresh && calibration.stage==Stage::Ready) calibration={};
        if (fresh && calibration.stage==Stage::Ready && (key&XINPUT_GAMEPAD_A)) {
            result=calibration.Recommendation(); return true;
        }
        if (fresh && ((key&XINPUT_GAMEPAD_X) || ((key&XINPUT_GAMEPAD_A) && calibration.stage!=Stage::Rest)))
            calibration.Begin(now);
        GhUiChrome chrome;
        chrome.title.set(L"Stick calibration");
        std::wstring status;
        auto zone=calibration.Recommendation();
        switch (calibration.stage) {
        case Stage::Idle: status=L"Release both sticks, then press A to measure drift."; break;
        case Stage::Rest: {
            const unsigned tenths=calibration.Elapsed(now)/100;
            status=L"Keep both sticks at rest · "+std::to_wstring(tenths/10)+L"."+
                std::to_wstring(tenths%10)+L" / 2.0 s"; break;
        }
        case Stage::Ready:
            status=L"Recommended movement "+std::to_wstring((zone.move*100+16383)/32767)+
                L"%  ·  look "+std::to_wstring((zone.look*100+16383)/32767)+L"%"; break;
        case Stage::Interrupted: status=L"Controller sampling stopped. Reconnect and measure again."; break;
        case Stage::Moved: status=L"A stick moved outside the rest range. Release both sticks and retry."; break;
        }
        if (!fresh) status=L"Connect a controller to see live stick readings.";
        chrome.status.setElided(status.c_str());
        if (calibration.stage==Stage::Ready) {
            chrome.addHint(GH_GLYPH_A,L"Use recommendation");
            chrome.addHint(GH_GLYPH_X,L"Measure again");
        } else if (calibration.stage!=Stage::Rest && fresh) chrome.addHint(GH_GLYPH_A,L"Measure");
        chrome.addHint(GH_GLYPH_B,L"Back");
        g_lui.dc->BeginDraw();
        auto body=GhUiPageChrome(chrome);
        auto left=GhUiCutLeft(body,GhUiW(body)*.5f);
        LuiDrawStick(left,L"Left stick",sample.lx,sample.ly,calibration.stage==Stage::Ready ? zone.move : 0,fresh);
        LuiDrawStick(body,L"Right stick",sample.rx,sample.ry,calibration.stage==Stage::Ready ? zone.look : 0,fresh);
        g_lui.dc->EndDraw();
        LuiPresent(); Sleep(16);
    }
}

static void LuiCalibrateSticks(const std::vector<LauncherItem>& games)
{
    ghtune::Deadzones values{};
    if (LuiMeasureSticks(values)) LuiOpenControllerBindings(games,&values);
}
