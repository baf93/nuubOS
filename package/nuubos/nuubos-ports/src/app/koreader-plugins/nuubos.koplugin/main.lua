--[[--
nuubOS: the open book's progress on the console's LED ring.

portsd gives the sandbox /status (NUUBOS_STATUS); a "progress" file there
(0..1000) is shown by nuubos-lightingd as a gauge, like the position of a
song. Written at every page, removed when the book closes. Outside nuubOS
(no NUUBOS_STATUS) the plugin does nothing.
--]]--

local WidgetContainer = require("ui/widget/container/widgetcontainer")

-- The profile's Confirm button (portsd NUUBOS_CONFIRM): with A and B
-- swapped in nuubOS, East presses and South goes back here too. Done when
-- KOReader loads its plugins (the file browser as well as the reader).
if os.getenv("NUUBOS_CONFIRM") == "east" then
    local ok, Gamepad = pcall(require, "device/sdl/gamepad")
    if ok and type(Gamepad) == "table" and type(Gamepad.button_key_names) == "table"
        and not Gamepad.nuubos_swapped then
        local names = Gamepad.button_key_names
        names[0], names[1] = names[1], names[0]
        Gamepad.nuubos_swapped = true
    end
end

local status_dir = os.getenv("NUUBOS_STATUS")

local NuubOS = WidgetContainer:extend{
    name = "nuubos",
    is_doc_only = true,
    last = nil,
}

function NuubOS:write(value)
    if not status_dir or value == self.last then return end
    self.last = value
    local path = status_dir .. "/progress"
    if value == nil then
        os.remove(path)
        return
    end
    local tmp = path .. ".tmp"
    local f = io.open(tmp, "w")
    if not f then return end
    f:write(string.format("%d\n", value))
    f:close()
    os.rename(tmp, path)
end

function NuubOS:update()
    local doc = self.ui and self.ui.document
    if not doc then return end
    local ok, percent = pcall(function()
        if doc.info.has_pages then
            return self.ui.paging:getLastPercent()
        end
        return self.ui.rolling:getLastPercent()
    end)
    if ok and type(percent) == "number" then
        self:write(math.max(0, math.min(1000, math.floor(percent * 1000 + 0.5))))
    end
end

function NuubOS:onReaderReady() self:update() end
function NuubOS:onPageUpdate() self:update() end
function NuubOS:onPosUpdate() self:update() end
function NuubOS:onCloseDocument() self:write(nil) end

return NuubOS
