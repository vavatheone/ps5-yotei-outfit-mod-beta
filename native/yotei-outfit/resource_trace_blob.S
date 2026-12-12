#if (REQUEST_MODE >= 25 && REQUEST_MODE <= 30) || REQUEST_MODE == 32 || REQUEST_MODE == 33 || REQUEST_MODE == 34 || REQUEST_MODE == 36 || REQUEST_MODE == 37 || REQUEST_MODE == 38 || REQUEST_MODE == 39 || REQUEST_MODE == 40
.section .rodata
.global resource_trace_blob_start
.global resource_trace_blob_end
resource_trace_blob_start:
.incbin RESOURCE_TRACE_BLOB_PATH
resource_trace_blob_end:
.global resource_pool_blob_start
.global resource_pool_blob_end
resource_pool_blob_start:
.incbin RESOURCE_POOL_BLOB_PATH
resource_pool_blob_end:
.global actor_binding_blob_start
.global actor_binding_blob_end
actor_binding_blob_start:
.incbin ACTOR_BINDING_BLOB_PATH
actor_binding_blob_end:
#if OUTFIT_MESH_CPU_TEST || OUTFIT_MESH_EQUIP_TEST
.global mesh_cpu_blob_start
.global mesh_cpu_blob_end
mesh_cpu_blob_start:
.incbin MESH_CPU_BLOB_PATH
mesh_cpu_blob_end:
#endif
#if REQUEST_MODE==39 || OUTFIT_MESH_DRAW_TRACE
.global draw_trace_blob_start
.global draw_trace_blob_end
draw_trace_blob_start:
#if REQUEST_MODE==39
.incbin DRAW_CONTEXT_BLOB_PATH
#elif OUTFIT_TRANSFORM_TRACE
.incbin TRANSFORM_TRACE_BLOB_PATH
#elif OUTFIT_VERTEX_BIND_TRACE
.incbin VERTEX_SET_TRACE_BLOB_PATH
#elif OUTFIT_TEXTURE_BIND_TRACE
.incbin TEXTURE_SET_TRACE_BLOB_PATH
#else
.incbin DRAW_TRACE_BLOB_PATH
#endif
draw_trace_blob_end:
#endif
#if OUTFIT_MESH_DRAW_FILTER
.global draw_filter_blob_start
.global draw_filter_blob_end
draw_filter_blob_start:
.incbin DRAW_FILTER_BLOB_PATH
draw_filter_blob_end:
#endif
#if OUTFIT_ALPHA_BIND_TEST
.global private_alpha_blob_start
.global private_alpha_blob_end
private_alpha_blob_start:
.incbin PRIVATE_ALPHA_BLOB_PATH
private_alpha_blob_end:
#endif
#if OUTFIT_SLOT_OVERRIDE_TEST
.global slot_streams_blob_start
.global slot_streams_blob_end
slot_streams_blob_start:
.incbin SLOT_STREAMS_BLOB_PATH
slot_streams_blob_end:
.global slot_fixed_blob_start
.global slot_fixed_blob_end
.balign 16
slot_fixed_blob_start:
.incbin SLOT_FIXED_BLOB_PATH
slot_fixed_blob_end:
#if OUTFIT_SLOT_COMBO
.global slot_combo_streams_start
.global slot_combo_streams_end
.balign 16
slot_combo_streams_start:
.incbin SLOT_COMBO_STREAMS_PATH
slot_combo_streams_end:
.global slot_combo_textures_start
.global slot_combo_textures_end
.balign 16
slot_combo_textures_start:
.incbin SLOT_COMBO_TEXTURES_PATH
slot_combo_textures_end:
.global slot_combo_alpha_start
.global slot_combo_alpha_end
.balign 16
slot_combo_alpha_start:
.incbin SLOT_COMBO_ALPHA_PATH
slot_combo_alpha_end:
.global slot_combo_phys_start
.global slot_combo_phys_end
.balign 16
slot_combo_phys_start:
.incbin SLOT_COMBO_PHYS_PATH
slot_combo_phys_end:
.global slot_torso_size2_start
.global slot_torso_size2_end
.balign 16
slot_torso_size2_start:
.incbin SLOT_TORSO_SIZE2_PATH
slot_torso_size2_end:
#endif
#endif
#endif
.section .note.GNU-stack,"",@progbits
