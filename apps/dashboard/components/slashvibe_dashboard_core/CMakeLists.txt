idf_component_register(
    SRCS
        slashvibe_app_state.c
        slashvibe_app_state_metrics.c
        slashvibe_app_state_names.c
        slashvibe_dashboard_action.c
        slashvibe_dashboard_core_presenter.c
        slashvibe_dashboard_render_state.c
        slashvibe_dashboard_state.c
        slashvibe_detail_interaction.c
        slashvibe_plugin_switcher.c
        slashvibe_token_metric_presentation.c
    INCLUDE_DIRS include
    REQUIRES sv_hostlink sv_hostlink_tasks)
