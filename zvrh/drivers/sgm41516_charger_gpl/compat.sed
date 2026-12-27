# Clean-room compatibility transform from GPL-2.0 sgm41512_chg.c to the
# KI5m V218 sgm41516_charger driver identity (DT/I2C/module ABI only).
s/SGM41512/SGM41516/g
s/sgm41512/sgm41516/g
s/\.compatible = "sgm,sgm41516_chg",/.compatible = "sgm41516_chg",/
# KI5m 5.4.254 charger-manager.h names slots 4/5 as CM_PPS_CHARGE_*_CMD
s/CM_FAST_CHARGE_ENABLE_CMD/CM_PPS_CHARGE_ENABLE_CMD/g
s/CM_FAST_CHARGE_DISABLE_CMD/CM_PPS_CHARGE_DISABLE_CMD/g
# Exact stock modinfo identity (description/license/i2c alias, no author)
/MODULE_AUTHOR/d
s/MODULE_LICENSE("GPL");/MODULE_LICENSE("GPL v2");/
s/MODULE_DEVICE_TABLE(of, sgm41516_charger_of_match);/MODULE_DEVICE_TABLE(of, sgm41516_charger_of_match);\nMODULE_DEVICE_TABLE(i2c, sgm41516_i2c_id);/
