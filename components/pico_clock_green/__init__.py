import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import ds3231
from esphome.const import CONF_ID

DEPENDENCIES = ["ds3231"]

pico_clock_green_ns = cg.esphome_ns.namespace("pico_clock_green")
PicoClockGreen = pico_clock_green_ns.class_("PicoClockGreen", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(PicoClockGreen),
        cv.Required("rtc_id"): cv.use_id(ds3231.DS3231Component),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    rtc = await cg.get_variable(config["rtc_id"])
    cg.add(var.set_rtc_hub(rtc))
