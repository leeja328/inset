module.exports = [
  {
    "type": "heading",
    "defaultValue": "Inset"
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Colors" },
      { "type": "color", "messageKey": "BackgroundColor", "defaultValue": "0x000000", "label": "Background" },
      { "type": "color", "messageKey": "TickColor", "defaultValue": "0xAAAAAA", "label": "Ticks" },
      { "type": "color", "messageKey": "HourTickColor", "defaultValue": "0xAAAAAA", "label": "Hour Ticks" },
      { "type": "color", "messageKey": "HandColor", "defaultValue": "0xFFFFFF", "label": "Hands" },
      { "type": "color", "messageKey": "TimeColor", "defaultValue": "0x555555", "label": "Digital Time" }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Ticks" },
      {
        "type": "toggle",
        "messageKey": "HourNumbers",
        "defaultValue": false,
        "label": "Hour Numbers",
        "description": "Replaces the hour ticks with thin numbers the size of a tick."
      },
      {
        "type": "toggle",
        "messageKey": "MinuteTicks",
        "defaultValue": false,
        "label": "Show Minute Ticks",
        "description": "Adds a tick for every minute. Ticks up to the current minute light up like a progress bar."
      },
      {
        "type": "toggle",
        "messageKey": "ThinMinuteTicks",
        "defaultValue": false,
        "label": "Thin Minute Ticks",
        "description": "Draws the minute ticks as crisp single-pixel lines."
      },
      { "type": "color", "messageKey": "ProgressColor", "defaultValue": "0xFFAA00", "label": "Progress Color" }
    ]
  },
  {
    "type": "section",
    "items": [
      { "type": "heading", "defaultValue": "Digital Time" },
      {
        "type": "toggle",
        "messageKey": "ShowDate",
        "defaultValue": false,
        "label": "Show Date Instead",
        "description": "Shows the day of the week (two letters) on top and the day of the month on the bottom."
      },
      {
        "type": "toggle",
        "messageKey": "RoundedDigits",
        "defaultValue": false,
        "label": "Rounded Center Digits",
        "description": "Curves the digital time in the center to fill the circle. The ticks stay the same.",
        "capabilities": ["ROUND"]
      },
      {
        "type": "select",
        "messageKey": "TimeWeight",
        "defaultValue": "1",
        "label": "Weight",
        "options": [
          { "label": "Thin", "value": "0" },
          { "label": "Regular", "value": "1" },
          { "label": "Thick", "value": "2" }
        ]
      }
    ]
  },
  {
    "type": "submit",
    "defaultValue": "Save Settings"
  }
];
