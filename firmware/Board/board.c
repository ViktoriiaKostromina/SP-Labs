#include "board.h"
#include "main.h"
#include <string.h>
#ifdef ST_RTOS
#include "events.h"
#endif
static SPI_HandleTypeDef spi;
static ADC_HandleTypeDef adc;
UART_HandleTypeDef huart2;
static void fail(void){Error_Handler();}
static void clock_init(void)
{
    RCC_OscInitTypeDef o={0};RCC_ClkInitTypeDef c={0};
    o.OscillatorType=RCC_OSCILLATORTYPE_HSI;o.HSIState=RCC_HSI_ON;o.HSIDiv=RCC_HSI_DIV1;o.HSICalibrationValue=RCC_HSICALIBRATION_DEFAULT;
    if(HAL_RCC_OscConfig(&o)!=HAL_OK)fail();
    c.ClockType=RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK|RCC_CLOCKTYPE_PCLK1;
    c.SYSCLKSource=RCC_SYSCLKSOURCE_HSI;c.SYSCLKDivider=RCC_SYSCLK_DIV1;c.AHBCLKDivider=RCC_HCLK_DIV1;c.APB1CLKDivider=RCC_APB1_DIV1;
    if(HAL_RCC_ClockConfig(&c,FLASH_LATENCY_1)!=HAL_OK)fail();
}
static void gpio_init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();__HAL_RCC_GPIOB_CLK_ENABLE();__HAL_RCC_GPIOC_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_4,GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOB,GPIO_PIN_0|GPIO_PIN_1,GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOA,GPIO_PIN_5|GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9,GPIO_PIN_RESET);
    GPIO_InitTypeDef g={0};g.Pin=GPIO_PIN_4|GPIO_PIN_5|GPIO_PIN_7|GPIO_PIN_8|GPIO_PIN_9;g.Mode=GPIO_MODE_OUTPUT_PP;g.Pull=GPIO_NOPULL;g.Speed=GPIO_SPEED_FREQ_HIGH;HAL_GPIO_Init(GPIOA,&g);
    g.Pin=GPIO_PIN_0|GPIO_PIN_1;HAL_GPIO_Init(GPIOB,&g);
    g.Pin=GPIO_PIN_1|GPIO_PIN_6;g.Mode=GPIO_MODE_INPUT;g.Pull=GPIO_PULLUP;HAL_GPIO_Init(GPIOA,&g);
    g.Pin=GPIO_PIN_0;g.Mode=GPIO_MODE_ANALOG;g.Pull=GPIO_NOPULL;HAL_GPIO_Init(GPIOA,&g);
#ifdef ST_RTOS
    g.Pin=GPIO_PIN_10|GPIO_PIN_11|GPIO_PIN_12;g.Mode=GPIO_MODE_OUTPUT_PP;g.Pull=GPIO_NOPULL;HAL_GPIO_Init(GPIOA,&g);
    g.Pin=GPIO_PIN_6|GPIO_PIN_7;HAL_GPIO_Init(GPIOB,&g);
#endif
    g.Pin=GPIO_PIN_3|GPIO_PIN_4|GPIO_PIN_5;g.Mode=GPIO_MODE_AF_PP;g.Pull=GPIO_NOPULL;g.Speed=GPIO_SPEED_FREQ_HIGH;g.Alternate=GPIO_AF0_SPI1;HAL_GPIO_Init(GPIOB,&g);
    g.Pin=GPIO_PIN_4;g.Pull=GPIO_PULLDOWN;HAL_GPIO_Init(GPIOB,&g);
    /* Allow both SPI slaves to leave reset before the first transaction. */
    HAL_GPIO_WritePin(GPIOB,GPIO_PIN_1,GPIO_PIN_RESET);HAL_Delay(2);HAL_GPIO_WritePin(GPIOB,GPIO_PIN_1,GPIO_PIN_SET);HAL_Delay(50);
}
static void uart_init(void)
{
    huart2.Instance=USART2;huart2.Init.BaudRate=115200;huart2.Init.WordLength=UART_WORDLENGTH_8B;huart2.Init.StopBits=UART_STOPBITS_1;
    huart2.Init.Parity=UART_PARITY_NONE;huart2.Init.Mode=UART_MODE_TX_RX;huart2.Init.HwFlowCtl=UART_HWCONTROL_NONE;
    huart2.Init.OverSampling=UART_OVERSAMPLING_16;huart2.Init.OneBitSampling=UART_ONE_BIT_SAMPLE_DISABLE;huart2.Init.ClockPrescaler=UART_PRESCALER_DIV1;
    huart2.AdvancedInit.AdvFeatureInit=UART_ADVFEATURE_NO_INIT;
    if(HAL_UART_Init(&huart2)!=HAL_OK)fail();
    HAL_NVIC_SetPriority(USART2_IRQn,1,0);/* Enable the vector once QF has started. */
    __HAL_UART_ENABLE_IT(&huart2,UART_IT_RXNE);
    SET_BIT(USART2->CR3,USART_CR3_EIE);
}
static void spi_init(void)
{
    __HAL_RCC_SPI1_CLK_ENABLE();spi.Instance=SPI1;spi.Init.Mode=SPI_MODE_MASTER;spi.Init.Direction=SPI_DIRECTION_2LINES;
    spi.Init.DataSize=SPI_DATASIZE_8BIT;spi.Init.CLKPolarity=SPI_POLARITY_LOW;spi.Init.CLKPhase=SPI_PHASE_1EDGE;
    spi.Init.NSS=SPI_NSS_SOFT;spi.Init.BaudRatePrescaler=SPI_BAUDRATEPRESCALER_128;spi.Init.FirstBit=SPI_FIRSTBIT_MSB;
    spi.Init.TIMode=SPI_TIMODE_DISABLE;spi.Init.CRCCalculation=SPI_CRCCALCULATION_DISABLE;spi.Init.CRCPolynomial=7;
    spi.Init.CRCLength=SPI_CRC_LENGTH_DATASIZE;spi.Init.NSSPMode=SPI_NSS_PULSE_DISABLE;
    if(HAL_SPI_Init(&spi)!=HAL_OK)fail();
}
static void adc_init(void)
{
    __HAL_RCC_ADC_CLK_ENABLE();adc.Instance=ADC1;adc.Init.ClockPrescaler=ADC_CLOCK_SYNC_PCLK_DIV4;
    adc.Init.Resolution=ADC_RESOLUTION_12B;adc.Init.DataAlign=ADC_DATAALIGN_RIGHT;adc.Init.ScanConvMode=ADC_SCAN_DISABLE;
    adc.Init.EOCSelection=ADC_EOC_SINGLE_CONV;adc.Init.LowPowerAutoWait=DISABLE;adc.Init.LowPowerAutoPowerOff=DISABLE;
    adc.Init.ContinuousConvMode=DISABLE;adc.Init.NbrOfConversion=1;adc.Init.DiscontinuousConvMode=DISABLE;
    adc.Init.ExternalTrigConv=ADC_SOFTWARE_START;adc.Init.ExternalTrigConvEdge=ADC_EXTERNALTRIGCONVEDGE_NONE;
    adc.Init.DMAContinuousRequests=DISABLE;adc.Init.Overrun=ADC_OVR_DATA_OVERWRITTEN;
    adc.Init.SamplingTimeCommon1=ADC_SAMPLETIME_79CYCLES_5;adc.Init.SamplingTimeCommon2=ADC_SAMPLETIME_79CYCLES_5;adc.Init.OversamplingMode=DISABLE;
    if(HAL_ADC_Init(&adc)!=HAL_OK)fail();
    ADC_ChannelConfTypeDef ch={0};ch.Channel=ADC_CHANNEL_0;ch.Rank=ADC_REGULAR_RANK_1;ch.SamplingTime=ADC_SAMPLINGTIME_COMMON_1;
    if(HAL_ADC_ConfigChannel(&adc,&ch)!=HAL_OK)fail();
    if(HAL_ADCEx_Calibration_Start(&adc)!=HAL_OK)fail();
}
static uint32_t micros(void)
{
    uint32_t ms,cycles,pending;
    do {
        ms=HAL_GetTick();
        cycles=SysTick->VAL;
        pending=SCB->ICSR & SCB_ICSR_PENDSTSET_Msk;
        if(pending)cycles=SysTick->VAL;
    } while(ms!=HAL_GetTick());
    return ms*1000u+(pending!=0)*((SysTick->LOAD+1u)/48u)+(SysTick->LOAD-cycles)/48u;
}
extern uint32_t _estack,_Min_Stack_Size;
static volatile uint32_t *stack_base(void)
{
    return (volatile uint32_t *)((uintptr_t)&_estack-(uintptr_t)&_Min_Stack_Size);
}
void st_board_paint_stack(void)
{
    uintptr_t safe=__get_MSP()-64u;
    for(volatile uint32_t *p=stack_base();(uintptr_t)p<safe;++p)*p=0x53c0315au;
}
static uint32_t stack_used(void)
{
    const volatile uint32_t *p=stack_base();
    while((uintptr_t)p<(uintptr_t)&_estack && *p==0x53c0315au)++p;
    return (uint32_t)((uintptr_t)&_estack-(uintptr_t)p);
}
void st_board_init(void){clock_init();gpio_init();uart_init();spi_init();adc_init();}
void Error_Handler(void){__disable_irq();for(;;){}}

uint32_t board_ms(void){return HAL_GetTick();}
uint32_t board_us(void){return micros();}
uint32_t platform_stack(void){return stack_used();}
bool board_key(unsigned key){return HAL_GPIO_ReadPin(GPIOA,key?GPIO_PIN_6:GPIO_PIN_1)==GPIO_PIN_RESET;}
void board_capture(bool on){HAL_GPIO_WritePin(GPIOA,GPIO_PIN_8,on?GPIO_PIN_SET:GPIO_PIN_RESET);}
void board_led(bool on){HAL_GPIO_WritePin(GPIOA,GPIO_PIN_5,on?GPIO_PIN_SET:GPIO_PIN_RESET);}
void board_reaction(bool on){HAL_GPIO_WritePin(GPIOA,GPIO_PIN_9,on?GPIO_PIN_SET:GPIO_PIN_RESET);}
bool board_adc(uint16_t *raw){
    GPIOA->BSRR=GPIO_PIN_7;
    bool valid=(ADC1->ISR&ADC_ISR_EOC)!=0;
    if(valid)*raw=(uint16_t)ADC1->DR;
    if(!(ADC1->CR&ADC_CR_ADSTART))SET_BIT(ADC1->CR,ADC_CR_ADSTART);
    GPIOA->BSRR=(uint32_t)GPIO_PIN_7<<16;return valid;
}
static bool outstanding;
static uint32_t byte_start;
void board_select(bool rf,bool active){
    HAL_GPIO_WritePin(rf?GPIOB:GPIOA,rf?GPIO_PIN_0:GPIO_PIN_4,active?GPIO_PIN_RESET:GPIO_PIN_SET);
}
void board_release(void){
    board_select(false,false);board_select(true,false);
    CLEAR_BIT(SPI1->CR1,SPI_CR1_SPE);
    if(SPI1->SR&SPI_SR_RXNE)(void)*(volatile uint8_t *)&SPI1->DR;
    (void)SPI1->SR;outstanding=false;
}
io_step board_byte(uint8_t tx,uint8_t *rx){
    if(!outstanding){
        if(!(SPI1->CR1&SPI_CR1_SPE))SET_BIT(SPI1->CR1,SPI_CR1_SPE);
        if(!(SPI1->SR&SPI_SR_TXE))return IO_FAIL;
        *(volatile uint8_t *)&SPI1->DR=tx;outstanding=true;byte_start=board_ms();
        return IO_WAIT;
    }
    if(!(SPI1->SR&SPI_SR_RXNE))return board_ms()-byte_start<10?IO_WAIT:IO_FAIL;
    *rx=*(volatile uint8_t *)&SPI1->DR;outstanding=false;return IO_DONE;
}
/* Console retains the immutable pool block until the ISR posts DRAIN. */
static char const *tx_cursor;
static unsigned tx_tail;
void board_send_line(char const *text){
    tx_cursor=text;tx_tail=0;
    SET_BIT(USART2->CR1,USART_CR1_TXEIE_TXFNFIE);
}
static uint32_t rx_errors;
uint32_t platform_lost(void){return rx_errors;}
/* A completed slot remains immutable until Console consumes LINE_SIG. */
typedef struct {uint32_t at; char text[64];} RxSlot;
static RxSlot rx_slots[3];
static volatile unsigned rx_head,rx_tail;
void board_take_line(LineEvt *out){
    RxSlot *s=&rx_slots[rx_head];
    if(out){memcpy(out->line,s->text,sizeof s->text);out->at=s->at;}
    taskENTER_CRITICAL();if(!out)++rx_errors;rx_head=(rx_head+1)%3;taskEXIT_CRITICAL();
}
void USART2_IRQHandler(void){
    static unsigned len;static bool discard;
    static const QEvt ready=QEVT_INITIALIZER(LINE_SIG);
    static const QEvt drain=QEVT_INITIALIZER(DRAIN_SIG);
    BaseType_t wake=pdFALSE;uint32_t flags=USART2->ISR;
    if(flags&(USART_ISR_ORE|USART_ISR_FE|USART_ISR_NE|USART_ISR_PE)){
        USART2->ICR=USART_ICR_ORECF|USART_ICR_FECF|USART_ICR_NECF|USART_ICR_PECF;
        ++rx_errors;discard=true;
    }
    if(flags&USART_ISR_RXNE_RXFNE){
        uint8_t c=(uint8_t)USART2->RDR;
        if(c=='\n'){
            if(!discard && len){
                unsigned next=(rx_tail+1)%3;
                rx_slots[rx_tail].at=board_us();rx_slots[rx_tail].text[len]=0;
                if(next!=rx_head && QACTIVE_POST_X_FROM_ISR(Console,&ready,1,&wake,0))rx_tail=next;
                else ++rx_errors;
            }
            len=0;discard=false;
        }else if(c!='\r' && !discard){
            if(c<32 || c>126 || len>=sizeof(rx_slots[0].text)-1){++rx_errors;discard=true;}
            else rx_slots[rx_tail].text[len++]=(char)c;
        }
    }
    if((flags&USART_ISR_TXE_TXFNF) && (USART2->CR1&USART_CR1_TXEIE_TXFNFIE)){
        if(*tx_cursor)USART2->TDR=(uint8_t)*tx_cursor++;
        else if(!tx_tail++){USART2->TDR='\r';}
        else{
            USART2->TDR='\n';
            CLEAR_BIT(USART2->CR1,USART_CR1_TXEIE_TXFNFIE);
            QACTIVE_POST_FROM_ISR(Console,&drain,&wake,0);
        }
    }
    portYIELD_FROM_ISR(wake);
}
void board_start_io(void){
    (void)HAL_ADC_Start(&adc);
    SET_BIT(SPI1->CR2,SPI_CR2_FRXTH);
    board_release();
    HAL_NVIC_EnableIRQ(USART2_IRQn);
}
