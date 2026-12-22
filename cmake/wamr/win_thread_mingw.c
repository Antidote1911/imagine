/* win_thread.c de WAMR pour MinGW. WAMR y déclare la limite de pile de chaque fil avec __declspec(thread), que GCC
   ignore : elle devenait commune à tous les fils, et les modules externes échouaient tous (« native stack overflow »)
   quand Windows plaçait les piles des fils de calcul sous celle du premier. */
#include "platform_api_vmcore.h"
#include "platform_api_extension.h"
#undef os_thread_local_attribute
#define os_thread_local_attribute __thread
#include WAMR_WIN_THREAD
