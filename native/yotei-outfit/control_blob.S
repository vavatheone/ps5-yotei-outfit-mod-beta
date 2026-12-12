.section .rodata
.global outfit_hook_blob_start
.global outfit_hook_blob_end
outfit_hook_blob_start:
.incbin OUTFIT_BLOB_PATH
outfit_hook_blob_end:
.section .note.GNU-stack,"",@progbits
