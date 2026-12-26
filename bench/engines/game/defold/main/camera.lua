-- The camera's top left at the nth frame, for the game and its HUD.
return function(shown)
	return math.floor(64.5 + 64 * math.sin(shown * 0.01)), math.floor(68.5 + 68 * math.sin(shown * 0.013))
end
