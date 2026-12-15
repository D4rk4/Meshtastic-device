// Included in the MUI display task. Keep access to the view's private model local to that task.
if (screensInitialised) {
    class M9Mesh final : public flipctl::Mesh
    {
        TFTView_320x240 &v;
        using Action = flipctl::Action;
        using Panel = flipctl::Panel;

      public:
        explicit M9Mesh(TFTView_320x240 &view) : v(view) {}

        flipctl::Status status() const override
        {
            const auto &radio = v.db.config.lora;
            const auto &ui = v.db.uiConfig;
            return {LoRaPresets::loRaRegionToString(radio.region),
                    radio.use_preset ? LoRaPresets::modemPresetToString(radio.modem_preset) : "Custom",
                    v.deviceRoleToString(static_cast<MeshtasticView::eRole>(v.db.config.device.role)),
                    lv_label_get_text(objects.battery_percentage_label),
                    v.db.user.long_name,
                    v.ownNode,
                    VALID_TIME(v.actTime) ? static_cast<uint32_t>(v.actTime) : 0U,
                    v.unreadMessages,
                    static_cast<int>((ui.screen_brightness * 100 + 127) / 255),
                    static_cast<int>(ui.screen_timeout),
                    static_cast<int>(MapTileSettings::getZoomLevel()),
                    v.db.config.position.gps_mode == meshtastic_Config_PositionConfig_GpsMode_ENABLED,
                    ui.alert_enabled && v.db.module_config.external_notification.enabled &&
                        v.db.module_config.external_notification.alert_message_buzzer,
                    radio.tx_enabled,
                    ui.settings_lock,
                    v.messagesRestored,
                    lv_obj_get_style_bg_image_src(objects.battery_image, LV_PART_MAIN) == &img_battery_bolt_image};
        }

        Panel panel() const override
        {
            if (v.screenLocked || lv_screen_active() != objects.main_screen || v.activeSettings != eNone ||
                !lv_obj_is_hidden(objects.initial_setup_panel) || !lv_obj_is_hidden(objects.msg_restore_panel) ||
                !lv_obj_is_hidden(objects.alert_panel) || !lv_obj_is_hidden(objects.msg_popup_panel) ||
                !lv_obj_is_hidden(objects.keyboard) || !lv_obj_is_hidden(objects.quick_chat_tab_view))
                return Panel::Dialog;
            if (v.activePanel == objects.home_panel)
                return Panel::Home;
            if (v.activePanel == objects.messages_panel)
                return Panel::Chat;
            if (v.activePanel == objects.map_panel && lv_obj_is_hidden(objects.map_osd_panel))
                return Panel::Map;
            if (v.activePanel == objects.controller_panel)
                return Panel::Controller;
            if (v.activePanel == objects.mesh_detector_panel || v.activePanel == objects.signal_scanner_panel ||
                v.activePanel == objects.trace_route_panel || v.activePanel == objects.tools_statistics_panel ||
                v.activePanel == objects.tools_packet_log_panel)
                return Panel::Tool;
            return Panel::Native;
        }

        const NodeStore::Records &nodes() const override { return v.nodeStore.records(); }

        const char *channelName(uint32_t id) const override
        {
            if (id >= c_max_channels || v.db.channel[id].role == meshtastic_Channel_Role_DISABLED || !v.channel[id])
                return nullptr;
            return lv_label_get_text(v.channel[id]);
        }

        flipctl::ChannelKey channelKey(uint32_t id) const override
        {
            return flipctl::classifyChannel(v.db.channel, c_max_channels, id);
        }

        uint32_t chatId() const override
        {
            return v.activeMsgContainer ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(v.activeMsgContainer->user_data))
                                        : UINT32_MAX;
        }

        unsigned chatCount() const override { return v.chats.size(); }

        uint32_t chatAt(unsigned index) const override
        {
            // The generated panel also contains a hidden design-time button.
            for (unsigned i = 0; i < lv_obj_get_child_count(objects.chats_panel); ++i) {
                auto *button = lv_obj_get_child(objects.chats_panel, i);
                if (button == objects.chats_button || lv_obj_is_hidden(button))
                    continue;
                if (index-- == 0) {
                    for (const auto &pair : v.chats)
                        if (pair.second == button)
                            return pair.first;
                    break;
                }
            }
            return UINT32_MAX;
        }

        const ChatHistory *history(uint32_t id) const override
        {
            const auto dm = v.messages.find(id);
            auto *container = id < c_max_channels ? v.channelGroup[id] : dm != v.messages.end() ? dm->second : nullptr;
            auto it = v.chatHistories.find(container);
            return it == v.chatHistories.end() ? nullptr : &it->second;
        }

        const char *reply(unsigned index) const override
        {
            auto *tabs = lv_tabview_get_content(objects.quick_chat_tab_view);
            // Start with routine replies. MUI places the emergency tab first.
            const auto count = lv_obj_get_child_count(tabs);
            for (unsigned i = 0; i < count; ++i) {
                auto *tab = lv_obj_get_child(tabs, (i + 1) % count);
                for (unsigned j = 0; j < lv_obj_get_child_count(tab); ++j) {
                    auto *button = lv_obj_get_child(tab, j);
                    if (!lv_obj_check_type(button, &lv_button_class) || !lv_obj_get_child_count(button))
                        continue;
                    auto *label = lv_obj_get_child(button, 0);
                    if (lv_obj_check_type(label, &lv_label_class) && lv_label_get_text(label)[0] && index-- == 0)
                        return lv_label_get_text(label);
                }
            }
            return nullptr;
        }

        lv_obj_t *input() const override { return objects.message_input_area; }

        bool act(Action action, uint32_t id) override
        {
            if (panel() == Panel::Dialog)
                return false;
            auto click = [](lv_obj_t *button) {
                if (!button || lv_obj_has_state(button, LV_STATE_DISABLED))
                    return false;
                lv_obj_send_event(button, LV_EVENT_CLICKED, nullptr);
                return true;
            };
            switch (action) {
            case Action::Classic:
                // Restore the space reserved for the native navigation rail.
                for (auto *panel : {objects.map_panel, objects.mesh_detector_panel, objects.trace_route_panel,
                                    objects.tools_statistics_panel, objects.tools_packet_log_panel}) {
                    lv_obj_set_pos(panel, LV_PCT(12), LV_PCT(10));
                    lv_obj_set_size(panel, LV_PCT(88), LV_PCT(90));
                }
                lv_obj_set_align(objects.signal_scanner_panel, LV_ALIGN_CENTER);
                lv_obj_set_pos(objects.signal_scanner_panel, 17, 12);
                lv_obj_set_size(objects.signal_scanner_panel, LV_PCT(85), 210);
                lv_obj_update_layout(objects.main_screen);
                if (v.map)
                    v.map->updateDimensions();
                return true;
            case Action::Home:
                return click(objects.home_button);
            case Action::Chat: {
                if (!v.messagesRestored || (id < c_max_channels ? !channelName(id) : !v.nodeIsMessagable(id)))
                    return false;
                auto it = v.chats.find(id);
                if (it != v.chats.end())
                    lv_obj_set_style_border_color(it->second, colorMidGray, LV_PART_MAIN);
                if (id < c_max_channels)
                    v.showMessages(static_cast<uint8_t>(id));
                else
                    v.showMessages(id);
                return panel() == Panel::Chat && chatId() == id;
            }
            case Action::Map:
                if (id && !v.nodePosition(id).hasCoordinates())
                    return false;
                lv_obj_set_pos(objects.map_panel, 0, 36);
                lv_obj_set_size(objects.map_panel, 320, 181);
                lv_obj_update_layout(objects.main_screen);
                if (v.activePanel != objects.map_panel)
                    click(objects.map_button);
                if (!v.map)
                    return false;
                v.map->updateDimensions();
                if (id)
                    v.nodePositionClicked(id);
                return true;
            case Action::PanUp:
                return click(objects.arrow_up_button);
            case Action::PanDown:
                return click(objects.arrow_down_button);
            case Action::PanLeft:
                return click(objects.arrow_left_button);
            case Action::PanRight:
                return click(objects.arrow_right_button);
            case Action::ZoomIn:
                return click(objects.zoom_in_button);
            case Action::ZoomOut:
                return click(objects.zoom_out_button);
            case Action::Center:
                if (!v.map)
                    return false;
                v.map->moveCurrent();
                return true;
            case Action::MapOptions:
                lv_obj_set_hidden(objects.map_osd_panel, false);
                v.setInputGroup(v.defaultPanelGroup);
                lv_group_focus_obj(objects.map_brightness_slider);
                return true;
            default:
                break;
            }

            // Always enter via the settings gate. PIN entry and configuration writes belong to MUI.
            if (!click(objects.settings_button))
                return false;
            if (v.db.uiConfig.settings_lock || action == Action::Settings)
                return true;
            lv_obj_t *const targets[] = {objects.basic_settings_brightness_button,
                                         objects.basic_settings_timeout_button,
                                         objects.basic_settings_alert_button,
                                         objects.basic_settings_role_button,
                                         nullptr,
                                         objects.tools_mesh_detector_button,
                                         objects.tools_signal_scanner_button,
                                         objects.tools_trace_route_button,
                                         objects.tools_statistics_button,
                                         objects.tools_packet_log_button};
            if (action == Action::Route && id && v.nodeRecord(id))
                v.selectNode(id);
            lv_tabview_set_active(objects.controller_tab_view, action >= Action::Detector ? 1 : 0, LV_ANIM_OFF);
            const auto index = static_cast<unsigned>(action) - static_cast<unsigned>(Action::Brightness);
            if (index >= std::size(targets) || !click(targets[index]))
                return false;
            if (panel() == Panel::Tool) {
                lv_obj_set_align(v.activePanel, LV_ALIGN_TOP_LEFT);
                lv_obj_set_pos(v.activePanel, 0, 24);
                lv_obj_set_size(v.activePanel, 320, 216);
            }
            return true;
        }
    };
    static M9Mesh mesh(*this);
    flipctl::meshwork::attachStorage(storage);
    flipctl::update(mesh, objects.main_screen, objects.home_show_qr_panel);
}
