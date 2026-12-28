import subprocess,re
src=subprocess.run(["git","-C","src/linux-mini","show","HEAD:drivers/gpu/drm/panel/panel-simple.c"],capture_output=True,text=True,check=True).stdout
a=src.index("static const struct drm_display_mode miyoo_mini_plus_panel_mode"); b=src.index("static const struct of_device_id dsi_of_match")
p="src/linux-74/drivers/gpu/drm/panel/panel-simple.c"; t=open(p).read()
assert "miyoo,mini-plus-panel" not in t
m="static const struct of_device_id dsi_of_match[] = {\n"
assert t.count(m)==1
t=t.replace(m,src[a:b]+m+'\t{\n\t\t.compatible = "miyoo,mini-plus-panel",\n\t\t.data = &miyoo_mini_plus_panel\n\t},\n')
open(p,"w").write(t)
