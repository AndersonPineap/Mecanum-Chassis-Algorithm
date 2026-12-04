#pragma once

#include "tim.h"

struct I2C_HandleTypeDef { bool busy = false; };
extern I2C_HandleTypeDef hi2c1;
constexpr unsigned I2C_FLAG_BUSY = 1;

inline bool __HAL_I2C_GET_FLAG(I2C_HandleTypeDef* bus, unsigned)
{
    return bus->busy;
}

HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef* bus, uint16_t address,
                                         uint8_t* data, uint16_t size, uint32_t timeout);
