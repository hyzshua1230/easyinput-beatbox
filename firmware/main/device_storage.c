#include "device_storage.h"

#include "nvs.h"
#include "nvs_flash.h"

#define STORAGE_NAMESPACE "beatbox"
#define STORAGE_KEY       "project"
#define STORAGE_MAGIC     0x42544258u
#define STORAGE_VERSION   1u

#define PREFS_NAMESPACE   "prefs"
#define PREFS_KEY         "device"
#define PREFS_MAGIC       0x42545046u
#define PREFS_VERSION     1u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    device_storage_snapshot_t snapshot;
} stored_project_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t size;
    device_preferences_t preferences;
} stored_preferences_t;

esp_err_t device_storage_init(void)
{
    return nvs_flash_init();
}

esp_err_t device_storage_load(device_storage_snapshot_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(STORAGE_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return err;
    }

    stored_project_t stored = {0};
    size_t size = sizeof(stored);
    err = nvs_get_blob(handle, STORAGE_KEY, &stored, &size);
    nvs_close(handle);
    if (err != ESP_OK) {
        return err;
    }
    if (size != sizeof(stored) || stored.magic != STORAGE_MAGIC ||
        stored.version != STORAGE_VERSION || stored.size != sizeof(stored.snapshot)) {
        return ESP_ERR_INVALID_VERSION;
    }

    *out = stored.snapshot;
    return ESP_OK;
}

esp_err_t device_storage_save(const device_storage_snapshot_t *snapshot)
{
    if (snapshot == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const stored_project_t stored = {
        .magic = STORAGE_MAGIC,
        .version = STORAGE_VERSION,
        .size = sizeof(stored.snapshot),
        .snapshot = *snapshot,
    };

    nvs_handle_t handle;
    esp_err_t err = nvs_open(STORAGE_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(handle, STORAGE_KEY, &stored, sizeof(stored));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

esp_err_t device_storage_load_preferences(device_preferences_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(PREFS_NAMESPACE, NVS_READONLY, &handle);
    if (err != ESP_OK) {
        return err;
    }

    stored_preferences_t stored = {0};
    size_t size = sizeof(stored);
    err = nvs_get_blob(handle, PREFS_KEY, &stored, &size);
    nvs_close(handle);
    if (err != ESP_OK) {
        return err;
    }
    if (size != sizeof(stored) || stored.magic != PREFS_MAGIC ||
        stored.version != PREFS_VERSION || stored.size != sizeof(stored.preferences)) {
        return ESP_ERR_INVALID_VERSION;
    }

    *out = stored.preferences;
    return ESP_OK;
}

esp_err_t device_storage_save_preferences(const device_preferences_t *prefs)
{
    if (prefs == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    const stored_preferences_t stored = {
        .magic = PREFS_MAGIC,
        .version = PREFS_VERSION,
        .size = sizeof(stored.preferences),
        .preferences = *prefs,
    };

    nvs_handle_t handle;
    esp_err_t err = nvs_open(PREFS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(handle, PREFS_KEY, &stored, sizeof(stored));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}
