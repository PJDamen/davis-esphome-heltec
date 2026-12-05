import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor, button, sensor, text_sensor
from esphome.components import time as time_
from esphome.const import CONF_ID, CONF_TIME_ID, CONF_UNIT_OF_MEASUREMENT

DEPENDENCIES = ["network"]
AUTO_LOAD = ["web_server_base"]

davis_dash_ns = cg.esphome_ns.namespace("davis_dash")
DavisDash = davis_dash_ns.class_("DavisDash", cg.Component)

CONF_TEMPERATURE = "temperature"
CONF_HUMIDITY = "humidity"
CONF_WIND_SPEED = "wind_speed"
CONF_WIND_GUST = "wind_gust"
CONF_PRESSURE = "pressure"
CONF_TILES = "tiles"
CONF_TEXT_TILES = "text_tiles"
CONF_WARNINGS = "warnings"
CONF_BUTTONS = "buttons"
CONF_SENSOR = "sensor"
CONF_LABEL = "label"
CONF_DECIMALS = "decimals"
CONF_TITLE = "title"

TILE_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_SENSOR): cv.use_id(sensor.Sensor),
        cv.Required(CONF_LABEL): cv.string,
        cv.Optional(CONF_UNIT_OF_MEASUREMENT, default=""): cv.string,
        cv.Optional(CONF_DECIMALS, default=1): cv.int_range(min=0, max=3),
    }
)
TEXT_TILE_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_SENSOR): cv.use_id(text_sensor.TextSensor),
        cv.Required(CONF_LABEL): cv.string,
    }
)
WARNING_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_SENSOR): cv.use_id(binary_sensor.BinarySensor),
        cv.Required(CONF_LABEL): cv.string,
    }
)

BUTTON_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_SENSOR): cv.use_id(button.Button),
        cv.Required(CONF_LABEL): cv.string,
    }
)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(DavisDash),
        cv.Required(CONF_TIME_ID): cv.use_id(time_.RealTimeClock),
        cv.Optional(CONF_TITLE, default="Weerstation"): cv.string,
        cv.Required(CONF_TEMPERATURE): cv.use_id(sensor.Sensor),
        cv.Required(CONF_HUMIDITY): cv.use_id(sensor.Sensor),
        cv.Required(CONF_WIND_SPEED): cv.use_id(sensor.Sensor),
        cv.Required(CONF_WIND_GUST): cv.use_id(sensor.Sensor),
        cv.Required(CONF_PRESSURE): cv.use_id(sensor.Sensor),
        cv.Optional(CONF_TILES, default=[]): cv.ensure_list(TILE_SCHEMA),
        cv.Optional(CONF_TEXT_TILES, default=[]): cv.ensure_list(TEXT_TILE_SCHEMA),
        cv.Optional(CONF_WARNINGS, default=[]): cv.ensure_list(WARNING_SCHEMA),
        cv.Optional(CONF_BUTTONS, default=[]): cv.ensure_list(BUTTON_SCHEMA),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    time_var = await cg.get_variable(config[CONF_TIME_ID])
    cg.add(var.set_time(time_var))
    cg.add(var.set_title(config[CONF_TITLE]))
    for key, setter in (
        (CONF_TEMPERATURE, "set_temperature"),
        (CONF_HUMIDITY, "set_humidity"),
        (CONF_WIND_SPEED, "set_wind_speed"),
        (CONF_WIND_GUST, "set_wind_gust"),
        (CONF_PRESSURE, "set_pressure"),
    ):
        s = await cg.get_variable(config[key])
        cg.add(getattr(var, setter)(s))
    for t in config[CONF_TILES]:
        s = await cg.get_variable(t[CONF_SENSOR])
        cg.add(
            var.add_tile(
                s, t[CONF_LABEL], t[CONF_UNIT_OF_MEASUREMENT], t[CONF_DECIMALS]
            )
        )
    for t in config[CONF_TEXT_TILES]:
        s = await cg.get_variable(t[CONF_SENSOR])
        cg.add(var.add_text_tile(s, t[CONF_LABEL]))
    for t in config[CONF_WARNINGS]:
        s = await cg.get_variable(t[CONF_SENSOR])
        cg.add(var.add_warning(s, t[CONF_LABEL]))
    for t in config[CONF_BUTTONS]:
        s = await cg.get_variable(t[CONF_SENSOR])
        cg.add(var.add_button(s, t[CONF_LABEL]))
