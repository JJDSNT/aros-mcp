/* Compile against the exact configuration exported with the Ports archives. */
#include <mbedtls/ssl.h>
#include <mbedtls/version.h>
#include <stdio.h>

#if !defined(MBEDTLS_SSL_CLI_C) || defined(MBEDTLS_SSL_SRV_C)
#error Expected the AROS Ports client profile
#endif

int main(void)
{
    mbedtls_ssl_config config;
    int status;

    puts("profile start");
    mbedtls_ssl_config_init(&config);
    status = mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_CLIENT,
                                        MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_config_free(&config);
    printf("ssl_config=%lu archive_version=%08x client_defaults=%d\n",
           (unsigned long)sizeof(config), mbedtls_version_get_number(), status);
    return status != 0 || mbedtls_version_get_number() != MBEDTLS_VERSION_NUMBER;
}
