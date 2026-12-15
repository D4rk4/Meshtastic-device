#pragma once

// Included by Themes.cpp after the device-ui role definitions.
static uint32_t flipCtlColor(ThemeColor role)
{
    constexpr uint32_t amber = 0xff8200;
    constexpr uint32_t ink = 0x100c08;
    const bool dark = theme == Themes::eDark;
    const uint32_t paper = dark ? ink : amber;
    const uint32_t text = dark ? amber : ink;
    switch (role) {
    case eTopPanelBg:
    case eTopImageBg:
    case eTabButtonActiveBg:
    case eTableHeadingBg:
        return ink;
    case eTopPanelText:
    case eTopImageRecolor:
    case eBatteryPercentageText:
    case eTabButtonActiveText:
    case eTableHeadingText:
        return amber;
    case eMainScreenStyle:
    case ePanelBg:
    case eButtonPanelBg:
    case eSettingsPanelBg:
    case eTabViewBg:
    case eTableItemBg:
    case eAlertPanelBg:
        return paper;
    case eMainButtonBg:
    case eSettingsButtonBg:
    case eSettingsLabelBg:
    case eNodePanelBg:
    case eTabButtonDefaultBg:
    case eTableItemDarkBg:
        return dark ? 0x2d1d0c : 0xe87500;
    case ePanelText:
    case ePanelBorder:
    case eSettingsPanelText:
    case eSettingsButtonText:
    case eSettingsButtonImageRecolor:
    case eNodePanelText:
    case eMainButtonText:
    case eMainButtonImageRecolor:
    case eTabViewText:
    case eTabButtonDefaultText:
    case eTableItemText:
    case eColorTextLabel:
    case eSpinnerIndicatorArc:
        return text;
    case eTableBorder:
    case eTableCellBorder:
    case eMainButtonBorder:
    case eSettingsPanelBorder:
    case eSettingsButtonBorder:
        return 0x99520d;
    default:
        return themeColor[role][dark ? 0 : 1];
    }
}
#define THEME(COLOR) flipCtlColor(COLOR)
