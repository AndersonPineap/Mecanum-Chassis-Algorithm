#pragma once

#include "tim.h"

struct UART_HandleTypeDef {};
extern UART_HandleTypeDef huart2, huart4;
HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef* uart, uint8_t* data, uint16_t size);
HAL_StatusTypeDef HAL_UART_Transmit_IT(UART_HandleTypeDef* uart, const uint8_t* data, uint16_t size);

extern "C" void HAL_UART_RxCpltCallback(UART_HandleTypeDef* uart);
extern "C" void HAL_UART_TxCpltCallback(UART_HandleTypeDef* uart);
extern "C" void HAL_UART_ErrorCallback(UART_HandleTypeDef* uart);
