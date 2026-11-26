idf_component_register(SRCS src/receiver.c src/slashvibe_hostlink_focus_shift.c src/task_transaction.c src/task_state_v6.c src/task_state.c src/task_pool.c src/snapshot_store.c src/task_reader.c
                       INCLUDE_DIRS include
                       PRIV_INCLUDE_DIRS private
                       REQUIRES sv_hostlink
                       PRIV_REQUIRES heap freertos log)
