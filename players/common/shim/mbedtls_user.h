/* mbedTLS options of the player, on top of its defaults: TLS 1.2 only, as the firmware's sdkconfig. */
#undef MBEDTLS_SSL_PROTO_TLS1_3
#undef MBEDTLS_PSA_CRYPTO_C
#undef MBEDTLS_PSA_CRYPTO_STORAGE_C
#undef MBEDTLS_PSA_ITS_FILE_C
#undef MBEDTLS_LMS_C
