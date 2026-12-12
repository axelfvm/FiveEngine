#pragma once
#include "five_project.h"
uint32_t five_crc32_step(uint32_t state,const void *data,size_t bytes);
int five_content_matrix_valid(const FiveMat4 *matrix);
