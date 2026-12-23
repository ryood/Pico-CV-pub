/* Windowsのホストテストで、CRTの診断を標準エラーへ出す。 */
#define WIN32_LEAN_AND_MEAN
/* Windows SDK 10.0.19041のヘッダーは準拠プリプロセッサでC5105を出す。 */
#pragma warning(push)
#pragma warning(disable: 5105)
#include <windows.h>
#pragma warning(pop)
#include <crtdbg.h>
#include <stdlib.h>

int pico_cv_test_main(void);

int main(void)
{
    SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(_WRITE_ABORT_MSG, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#ifdef _DEBUG
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    return pico_cv_test_main();
}
