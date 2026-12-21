-- Small dioramas built in half-unit cells, with finer models for the moving pieces.
local M = {}

local colors = {
	chrome=0xc4e4e6, ruby=0xc63354, deep=0x366782, ripple=0x3c7088, ink=0x304058, slate=0x566589, stone=0xada0a2, pearl=0xfff3d9, butter=0xffda8b,
	wood=0xbe7854, plank=0xecaa71, bark=0x774952, sand=0xf5c591, rust=0xba5054,
	red=0xef7260, pink=0xf8a1ac, lemon=0xffc749, peach=0xffae7f, violet=0x9a83b9,
	teal=0x388880, fir=0x407974, leaf=0x71ae72, lime=0xb9d875, mint=0x94d8ae,
	ocean=0x397e99, sea=0x52aec0, surf=0x71cdd0, foam=0xb0ece2, sky=0x8ddcec,
	lamp=0xffda73, denim=0x4c79ab, lilac=0xc6a0d8, biscuit=0xd4936e,
}

local function makePalette()
	local palette, names, ids = g_palette.new(), {}, {}
	for name in pairs(colors) do names[#names + 1] = name end
	table.sort(names)
	palette:setSize(#names)
	for i, name in ipairs(names) do
		local rgb = colors[name]
		ids[name] = i - 1
		palette:setColor(i - 1, math.floor(rgb / 65536), math.floor(rgb / 256) % 256, rgb % 256)
	end
	palette:setMaterial(ids.lamp, "emit", 0.55)
	return palette, ids
end

local function disc(b, x, y, z, r, h, color)
	for dz = -r, r do
		local w = math.floor(math.sqrt(r * r + r * 0.5 - dz * dz))
		b(x - w, y, z + dz, w * 2 + 1, h, 1, color)
	end
end

local function puff(b, x, y, z, r, color, top)
	for i = -r, r do
		local w = math.floor(math.sqrt(r * r - i * i * 0.86))
		disc(b, x, y + i, z, w, 1, i > r * 0.4 and top or color)
	end
end

local function tree(b, x, z, h, theme)
	b(x - 1, 0, z - 1, 3, h, 3, "wood")
	if theme == "desert" then
		for i = 0, 6 do
			local a = i * 2 * math.pi / 7
			for r = 1, 7 do
				local w = r == 7 and 0 or 1
				b(x + math.floor(math.cos(a) * r) - w, h + 2 - math.floor((r - 3)^2 / 4),
					z + math.floor(math.sin(a) * r) - w, 2*w+1, 2, 2*w+1, i%2 == 0 and "leaf" or "lime")
			end
		end
		puff(b, x+1, h-1, z+1, 2, "bark", "wood")
	else
		local blossom = theme == "arcade"
		puff(b, x, h, z, 6, blossom and "pink" or "leaf", blossom and "peach" or "lime")
		puff(b, x-3, h-2, z+2, 4, blossom and "lilac" or "fir", blossom and "pink" or "leaf")
		puff(b, x+4, h, z, 3, blossom and "red" or "teal", blossom and "pink" or "mint")
	end
end

local function lighthouse(b, x, z)
	for i = 0, 18 do
		disc(b, x, i, z, 5 - math.floor(i / 9), 1, i%10 < 5 and "pearl" or "red")
	end
	for _, y in ipairs({ 5, 12 }) do
		b(x-1,y,z+3,3,3,2,"ink")
		b(x,y+1,z+4,1,1,1,"lamp")
	end
	disc(b,x,19,z,6,1,"ink")
	disc(b,x,20,z,5,1,"butter")
	disc(b,x,21,z,3,4,"lamp")
	for _, a in ipairs({-2,2}) do for _, c in ipairs({-2,2}) do b(x+a,21,z+c,1,4,1,"ink") end end
	for i = 0, 4 do disc(b,x,25+i,z,5-i,1,i==0 and "rust" or "red") end
	b(x,29,z,1,3,1,"ink")
	b(x+1,30,z,4,2,1,"lemon")
end

local function cabin(b,x,z,paint,clock)
	b(x-7,0,z-4,15,10,9,paint)
	for _, a in ipairs({-5,0,5}) do
		b(x+a-1,3,z+5,3,5,1,"ink")
		b(x+a-1,4,z+5,3,3,1,"sky")
		b(x+a-2,2,z+5,5,1,1,"pearl")
	end
	for a = -6,6 do
		b(x-9,15-math.abs(a),z+a,19,2,1,math.abs(a)==6 and "bark" or "red")
	end
	b(x+5,14,z-2,2,6,2,"bark")
	for a = -8,8 do
		b(x+a,8,z+5,1,1,4,math.floor(a/2)%2==0 and "pearl" or "lemon")
		b(x+a,7,z+8,1,1,1,math.floor(a/2)%2==0 and "pearl" or "lemon")
	end
	if clock then
		b(x-4,12,z+1,9,12,5,"teal")
		b(x-3,14,z+6,7,7,1,"pearl")
		b(x,17,z+7,1,3,1,"ink"); b(x,17,z+7,3,1,1,"ink")
		for i=0,5 do b(x-5+i,23+i,z+i,11-i*2,1,11-i*2,"slate") end
	end
end

local function parasol(b,x,z,paint)
	b(x,0,z,1,9,1,"pearl")
	for i=-5,5 do for j=-5,5 do
		local r=i*i+j*j
		if r<=30 then
			local stripe=math.floor(math.atan(i,j)*6/math.pi)%2==0
			b(x+i,10-math.floor(r/9),z+j,1,1,1,stripe and "pearl" or paint)
		end
	end end
	b(x,11,z,1,1,1,"lemon")
	b(x-5,0,z+2,4,1,6,"pearl"); b(x-5,1,z+2,4,2,1,paint)
	b(x-5,1,z+4,4,1,1,paint)
end

local function spectator(b,x,y,z,paint)
	b(x-1,y,z-1,3,3,3,paint)
	b(x-2,y+3,z-2,5,4,5,"peach")
	for _, dx in ipairs({-1,1}) do
		b(x+dx,y+4,z+2,1,1,1,"ink"); b(x+dx,y-1,z,1,1,2,"ink")
	end
	b(x-2,y+6,z-2,5,2,6,paint)
	b(x-1,y+8,z-1,3,1,3,paint)
	b(x,y+9,z,1,1,1,"butter")
end

local function duck(b, small)
	local body = small and "lemon" or "pearl"
	for _, z in ipairs({-5,5}) do
		b(-7,1,z,8,1,1,"foam"); b(-9,1,z*6/5,3,1,1,"pearl")
	end
	puff(b,0,4,0,4,body,body)
	b(-6,4,-2,5,3,5,body); b(-7,6,-1,2,2,3,body)
	for _, z in ipairs({-4,4}) do b(-4,4,z,6,2,1,small and "butter" or "sand") end
	puff(b,3,9,0,4,small and body or "teal",small and "butter" or "mint")
	for _, z in ipairs({-3,3}) do b(4,9,z,2,2,1,"ink") end
	b(6,7,-2,4,2,5,"lemon"); b(7,7,-2,3,1,5,"peach")
end

local function boat(b,paint)
	for i=-14,14 do
		local w=math.min(7,15-i,19+i)
		b(i,0,-w+1,1,2,2*w-1,"ink")
		b(i,2,-w,1,4,2*w+1,paint)
		b(i,6,-w,1,1,2*w+1,"pearl")
		b(i,7,1-w,1,1,2*w-1,"plank")
	end
	b(-7,8,-5,12,7,11,"pearl"); b(-6,11,-5,10,3,11,"denim")
	b(-7,11,-4,12,3,9,"sky")
	for _,x in ipairs({-4,0}) do b(x,11,-5,1,3,11,"pearl") end
	b(-8,15,-6,14,2,13,paint); b(-2,17,0,1,7,1,"bark")
	b(-6,21,0,4,2,1,"lemon"); b(-11,7,-1,3,6,3,"ink"); b(-11,11,-1,3,1,3,"red")
	for _,z in ipairs({-8,8}) do
		b(-15,1,z,22,1,1,"foam"); b(-19,1,z*9/8,9,1,1,"pearl")
		for _,x in ipairs({-10,7}) do
			b(x,4,z,4,4,1,"ink"); b(x+1,5,z,2,2,1,paint)
		end
	end
end

local function express(b)
	-- Brass hoops, a split windscreen and an open passenger coach.
	for x=0,17 do for y=-4,4 do
		local w=math.floor(math.sqrt(18-y*y))
		local band=x==1 or x==9 or x==15
		b(x,9+y,-w,1,1,2*w+1,band and "lemon" or x>=14 and "ink" or "teal")
	end end
	b(-10,4,-5,29,2,11,"red"); b(-10,6,-5,10,10,11,"rust")
	b(-9,10,-5,8,5,11,"sky"); b(-5,10,-5,1,5,11,"butter")
	b(-11,16,-6,13,2,13,"ink"); b(13,13,-1,3,5,3,"ink")
	b(12,17,-2,5,2,5,"slate"); b(5,12,-1,3,3,3,"lemon")
	b(18,9,-1,2,3,3,"lamp"); b(-33,4,-5,21,5,11,"lemon")
	b(-14,3,-1,5,2,3,"ink")
	for i=0,3 do b(-32+6*i,9,-5,1,6,11,"red") end
	for i=0,2 do spectator(b,-29+6*i,7,0,({"red","denim","teal"})[i+1]) end
	b(-34,16,-6,23,2,13,"red")
	for _,z in ipairs({-5,5}) do
		for _,x in ipairs({-29,-17,-6,2,9,16}) do
			b(x-2,0,z,5,6,1,"ink"); b(x-3,1,z,7,4,1,"ink"); b(x-1,2,z,3,2,1,"butter")
		end
		b(-6,3,z>0 and 6 or -6,22,1,1,"stone")
	end
end

local function biplane(b)
	b(-12,5,-2,23,5,5,"red"); b(-12,5,-7,4,1,15,"pearl")
	b(-12,8,-1,3,6,3,"red"); b(9,4,-3,3,7,7,"ink")
	b(-4,10,-2,4,2,5,"sky"); b(0,10,-2,2,2,5,"ink")
	for _,y in ipairs({4,13}) do
		b(0,y,-17,7,1,35,"butter"); b(1,y,-18,5,1,37,"lemon")
		for _,s in ipairs({-1,1}) do b(0,y,14*s-1,7,1,3,"red") end
	end
	for _,s in ipairs({-1,1}) do
		b(3,5,s*12,1,8,1,"ink"); b(4,0,s*3,3,4,2,"ink")
	end
	b(11,7,0,3,1,1,"red")
end

-- Each miniature has its own substrate and silhouette. The fairway sits above it.
local function surroundings(b,course,w,d,random)
	local scene=course.setting
	local base=({kart="leaf",works="sand",clock="violet",pool="fir",dunes="sand",alpine="pearl",
		airfield="leaf",volcano="rust",circus="pink",neon="ink",fort="teal",garden="surf"})[scene] or "sea"
	local accent=({kart="lime",works="biscuit",clock="lilac",pool="teal",dunes="butter",alpine="sky",
		airfield="lime",volcano="lemon",circus="peach",neon="slate",fort="sea",garden="foam"})[scene] or "surf"
	local margin=scene=="pool" and 7 or 10
	for z=-margin,d+margin do
		local notch=math.max(0,-z,z-d)
		local lip=scene=="pool" and 7 or 10-math.floor(notch*notch/10+2*math.sin(z*0.32))
		b(-lip,0,z,w+2*lip,2,1,base=="sea" and "ocean" or "bark")
		b(-lip,2,z,w+2*lip,1,1,base)
		for _=1,3 do b(random(w-8),2,z,random(6)+1,1,1,accent) end
	end
	local function onLand(x,y,z,dx,dy,dz,color) b(x,y+3,z,dx,dy,dz,color) end
	local function rock(x,z,r,h,c,cap)
		for y=0,h do
			local width=math.max(1,r-math.floor(y*r*0.7/h))
			disc(b,x,y+3,z,width,1,y>=h*0.7 and cap or c)
		end
	end
	local function pennants(x,z,n)
		for i=0,n do
			if i%12==0 then b(x+i,3,z,1,13,1,"bark") end
			local y=16-math.floor(3*math.sin(math.pi*(i%12)/12))
			b(x+i,y,z,1,1,1,"pearl")
			if i%4==0 then b(x+i-1,y-3,z,3,3,1,i%8==0 and "red" or "lemon") end
		end
	end
	if scene=="kart" then
		for i=0,2 do
			local x=36+i*49
			for row=0,2 do
				local z=9-6*row
				b(x,3,z,42,3+row*4,6,"slate")
				b(x,5+row*4,z,42,1,6,"chrome")
				for j=0,5 do spectator(b,x+3+7*j,7+4*row,z+2,({"red","lemon","sky","pink"})[1+random(4)]) end
			end
			for _,k in ipairs({0,40}) do b(x+k,3,-4,2,26,2,"ink") end
			for j=0,6 do b(x+6*j,29,-5,6,2,18,j%2==0 and "pearl" or "red") end
		end
		for x=34,w-34,8 do
			for j=0,2 do
				disc(b,x,3+j*2,d-9,3,2,x%16<8 and "red" or "pearl")
				disc(b,x,3+j*2,d-9,1,2,"ink")
			end
		end
		for _,x in ipairs({17,w-17}) do
			b(x,3,12,2,16,2,"ink")
			b(x-3,19,12,8,5,3,"slate")
			for j=0,2 do b(x-2+2*j,20,15,1,3,1,j==2 and "lime" or "red") end
		end
	elseif scene=="freight" then
		for i=0,2 do
			local x=8+i*44
			b(x,3,-7,31,3,17,"wood")
			for j=0,3 do
				local c=({"red","denim","butter","teal"})[1+(i+j)%4]
				b(x+7*j,6,-6,6,6,13,c)
				b(x+7*j+2,6,-6,1,6,13,"ink")
				b(x+7*j,12,-6,6,1,13,c)
			end
			spectator(b,x+28,7,5,"lemon")
		end
		for x=22,w-20,14 do
			b(x,3,d-3,3,5,3,"bark"); b(x,8,d-3,3,1,3,"pearl")
		end
	elseif scene=="clock" then
		cabin(onLand,12,0,"teal",true)
		cabin(onLand,w-12,0,"pink",true)
		for i=0,7 do
			local x=24+i*10
			b(x,3,-3,3,6,3,"slate")
			puff(b,x+1,11,-2,3,"lemon","butter")
			b(x,15,-3,3,1,3,"lamp")
		end
		for _,x in ipairs({-4,w+4}) do
			for z=8,d-5,14 do tree(onLand,x,z,7,"arcade") end
		end
	elseif scene=="works" then
		for x=10,w-10,8 do
			b(x,3,d+3,7,3,2,x%16==2 and "red" or "pearl")
			if x%24==10 then b(x,6,d+3,2,2,2,"lamp") end
		end
		for _=0,8 do rock(54+random(12),55+random(8),5,random(9)+3,"stone","slate") end
		for i=0,4 do
			b(121,3+3*i,43+i%2,11,3,4,"rust")
			b(121,5+3*i,44+i%2,11,1,2,"red")
		end
		for _,z in ipairs({4,19,34}) do spectator(b,w+4,4,z,"lemon") end
	elseif scene=="garden" then
		for x=8,w-5,16 do
			tree(onLand,x,-1,8+random(6),"arcade")
			b(x,3,d+2,2,6,2,"slate"); b(x-1,9,d+1,4,3,4,"lamp"); b(x-2,12,d,6,1,6,"ink")
		end
		for _,x in ipairs({-3,w+4}) do
			for z=8,d-5,6 do rock(x,z,3,2+random(7),"slate","leaf") end
		end
	elseif scene=="fort" then
		for x=98,w-8 do
			b(x,3,9,1,10,6,"stone")
			if x%5<3 then b(x,13,9,1,3,6,"pearl") end
		end
		for _,x in ipairs({99,138,w-9}) do
			disc(b,x,3,12,6,15,"sand"); disc(b,x,18,12,7,2,"pearl")
			for i=0,7 do disc(b,x,20+i,12,7-i,1,"rust") end
			b(x,28,12,1,7,1,"bark"); b(x,33,12,6,3,1,"lemon")
		end
		for i=0,5 do tree(onLand,4+i*7,d-3+random(4),5+random(3),"ruins") end
	elseif scene=="dunes" then
		for i=0,16 do b(74+i,3+i,54+i,34-2*i,1,34-2*i,i%3==0 and "plank" or "butter") end
		b(89,3,71,5,6,16,"bark")
		for _,x in ipairs({-3,w+3}) do
			for z=4,d-4,19 do tree(onLand,x,z,9+random(6),"desert") end
		end
		for _=1,12 do rock(random(w-8)+4,-2,4,3+random(9),"red","peach") end
	elseif scene=="pool" or scene=="neon" then
		local paint=scene=="pool" and "wood" or "violet"
		for _,z in ipairs({-4,d+4}) do
			b(-7,3,z-3,w+14,4,7,paint)
			for x=7,w-7,8 do b(x,7,z,2,1,2,scene=="pool" and "pearl" or "lamp") end
		end
		for _,x in ipairs({-4,w+4}) do b(x-3,3,0,7,4,d,paint) end
		if scene=="pool" then
			for _,x in ipairs({-3,w/2,w+3}) do for _,z in ipairs({-3,d+3}) do
				disc(b,x,7,z,5,1,"butter");disc(b,x,8,z,4,1,"ink")
			end end
			for i=0,1 do
				b(-6+i*3,7,10,2,2,24,"bark"); b(-6+i*3,7,34,2,2,29,"plank")
				b(-6+i*3,7,63,2,2,3,"sky")
			end
		else
			for i=0,8 do
				local h=6+random(16)
				b(i*12,7,-6,10,h,7,"slate")
				for j=2,h-2,4 do b(i*12+1,7+j,1,8,2,1,i%2==0 and "pink" or "sky") end
			end
			for _,x in ipairs({-4,w+4}) do for z=6,d-5,8 do
				puff(b,x,9,z,3,"ruby","pink")
			end end
		end
	elseif scene=="regatta" then
		pennants(10,-2,180)
		for i=0,2 do
			local x,z=30+i*65,d+2
			b(x,3,z,17,3,5,i==1 and "teal" or "red"); b(x+8,6,z+2,1,16,1,"wood")
			for j=0,12 do b(x+7-j//2,20-j,z+2,j//2+1,1,1,j%5==0 and "lemon" or "pearl") end
		end
	elseif scene=="reef" then
		for i=0,35 do
			local a=i*math.pi/18
			local x,z=math.floor(w/2+(w/2+3)*math.cos(a)),math.floor(d/2+(d/2+3)*math.sin(a))
			rock(x,z,4,4+random(5),"teal","mint")
			for j=-1,1 do b(x+2*j,5,z,1,4+random(6),2,i%2==0 and "red" or "pink") end
		end
		disc(b,w/2,3,d/2,10,2,"sand")
		tree(function(x,y,z,dx,dy,dz,c) b(x,y+5,z,dx,dy,dz,c) end,w/2,d/2,12,"desert")
	elseif scene=="circus" then
		pennants(26,-2,60)
		for _,x in ipairs({8,w-8}) do
			disc(b,x,3,2,10,8,"pearl")
			for i=0,10 do
				local r=11-i
				for u=-r,r do
					local span=math.floor(math.sqrt(r*r-u*u))
					b(x+u,11+i,2-span,1,1,2*span+1,math.abs(u)%6<3 and "ruby" or "pearl")
				end
			end
			b(x,22,2,1,6,1,"ink"); b(x,26,2,5,2,1,"red")
		end
		for x=7,w-8,8 do spectator(b,x,4,d+4,x%3==0 and "teal" or "red") end
	elseif scene=="alpine" then
		for i=0,8 do rock(6+i*13,1,10,12+random(21),"slate","pearl") end
		for _,z in ipairs({-1,d+2}) do for x=4,w-2,10 do
			for i=0,3 do disc(b,x,4+i*3,z,5-i,3,i==3 and "pearl" or "fir") end
		end end
		cabin(onLand,w-14,d-2,"red",false)
	elseif scene=="airfield" then
		for x=7,w-6,9 do
			for _,z in ipairs({10,d+3}) do b(x,3,z,2,2,2,"ink"); b(x,5,z,2,1,2,"lamp") end
		end
		for i=-15,15 do
			local h=10+math.floor(math.sqrt(225-i*i)*0.45)
			b(39+i,3,-6,1,h,13,"slate"); b(39+i,3+h,-7,1,2,15,"chrome")
		end
		b(27,3,7,25,9,1,"ink")
		disc(b,w-15,3,2,5,17,"pearl"); disc(b,w-15,20,2,8,2,"red")
		disc(b,w-15,22,2,7,5,"denim"); disc(b,w-15,27,2,8,2,"pearl")
		b(w-15,29,2,1,5,1,"ink"); b(w-15,34,2,1,2,1,"lamp")
	elseif scene=="volcano" then
		for x=0,w-2,8 do
			rock(x,-1,6,random(20)+8,"ink","rust")
			rock(x,d+3,5,random(6)+3,"slate","ink")
		end
		for z=4,d-3,6 do
			rock(w+3,z,4,random(9)+6,"rust","lemon")
			b(-6,3,z,4,2,4,"ink"); b(-5,5,z+1,2,2,2,"lamp")
		end
	elseif scene=="pirates" then
		b(30,3,0,31,5,11,"wood"); b(29,8,-1,33,2,13,"bark")
		for _,x in ipairs({37,53}) do
			b(x,10,5,1,25,1,"bark")
			for y=0,15 do b(x-6,14+y,5+math.floor(3*math.sin(y/5)),13,1,1,y%8<4 and "pearl" or "red") end
			b(x,31,5,8,4,1,"ink"); b(x+3,32,6,2,2,1,"pearl")
		end
		for _,x in ipairs({12,w-14}) do
			disc(b,x,3,d-8,12,2,"sand")
			tree(onLand,x-4,d-10,12,"desert")
			b(x+2,5,d-8,8,5,5,"bark"); b(x+3,10,d-7,6,1,3,"lemon")
		end
	end
end

local function shoreline(b, course, index, width, depth)
	local w, d = width*2, depth*2
	local function random(n)
		index = index * 16807 % 2147483647
		return index % n
	end
	if course.setting~="station" then return surroundings(b,course,w,d,random) end
	-- Follow the fairway with an irregular shelf, a sandy beach and a foam line.
	local near, far = d, 0
	for _,p in ipairs(course.outline) do
		near,far=math.min(near,p[2]),math.max(far,p[2])
	end
	for z=0,d+9 do
		local row=math.min(2*far-1,math.max(2*near+6,z))
		local left,right=w,0
		local a=course.outline[#course.outline]
		for _,c in ipairs(course.outline) do
			if (2*a[2]>row)~=(2*c[2]>row) then
				local x=2*a[1]+(c[1]-a[1])*(row-2*a[2])/(c[2]-a[2])
				left,right=math.min(left,x),math.max(right,x)
			end
			a=c
		end
		local shore=math.max(0,z-d+4)
		local x0=math.floor(left-12+2*math.sin(z/5)+shore*0.7)
		local x1=math.ceil(right+12+3*math.sin(z/8)-shore*0.7)
		for j=0,3 do
			local inset=j*3+random(2)
			b(x0+inset,j,z,x1-x0-2*inset,1,1,({"sea","surf","foam","sand"})[j+1])
		end
		if z<d-8 then b(x0+11,4,z,x1-x0-22,1,1,"leaf") end
	end
	-- Timber quay and the seaside railway.
	for x=0,w-1 do
		b(x,6,-10,1,2,12,x%3==0 and "wood" or "plank")
		if x%10==0 then
			b(x,3,-12,2,7,2,"bark"); b(x,10,-12,2,1,2,"butter")
		end
		if x%3==0 then b(x,8,-10,2,1,9,"bark") end
	end
	for _,z in ipairs({-9,-3}) do b(0,9,z,w,1,1,"slate") end
	for _,x in ipairs({0,w-23}) do
		-- Leave the full train clearance between the stone piers.
		for _,z in ipairs({-15,0}) do b(x,0,z,23,23,4,"slate") end
		for i=0,20,5 do
			for z=-15,9,5 do
				local y=z<0 and 22 or 0
				local h=math.floor(30+random(7)-i%4-0.8*math.max(z,0))
				b(x+i,y,z,5,h-y,5,"stone")
				b(x+i,h,z,5,2,5,h>31 and "pearl" or "leaf")
			end
		end
	end
	disc(b,16,0,31,11,7,"stone")
	disc(b,16,7,31,10,1,"lime")
	lighthouse(function(x,y,z,dx,dy,dz,c) b(x,y+8,z,dx,dy,dz,c) end,16,31)
	local function beach(x,y,z,dx,dy,dz,c) b(x,y+4,z,dx,dy,dz,c) end
	disc(b,81,0,d-3,12,4,"sand")
	parasol(beach,81,d-3,"red")
	spectator(b,87,5,d-1,"teal")
	disc(b,105,0,d+2,11,4,"sand")

end

local function crab(b)
	puff(b,0,4,0,4,"red","peach")
	for _,s in ipairs({-1,1}) do
		b(2*s,6,2,1,4,1,"rust"); b(2*s-1,9,1,3,3,3,"pearl")
		b(2*s,10,4,1,2,1,"ink")
		b(5*s-2,4,2,5,4,3,"red"); b(6*s,8,2,1,2,3,"red")
		for z=-3,2,2 do b(4*s-2,1,z,5,2,1,"rust") end
	end
end

local function buoy(b)
	disc(b,0,0,0,5,1,"foam"); disc(b,0,1,0,3,2,"red"); disc(b,0,3,0,2,2,"pearl")
	b(-1,5,-1,3,2,3,"red"); b(0,7,0,1,3,1,"lamp")
end

local function mole(b)
	puff(b,0,6,0,6,"bark","wood")
	puff(b,0,12,0,7,"wood","biscuit")
	for _,s in ipairs({-1,1}) do
		puff(b,s*5,17,0,2,"bark","wood")
		b(s*3-1,12,6,2,3,1,"ink"); b(s*3,14,7,1,1,1,"pearl")
		b(s*5-1,10,5,3,1,1,"pink")
		puff(b,s*6,5,4,2,"wood","sand")
	end
	b(-3,8,6,7,4,2,"butter"); b(-1,11,8,3,2,1,"ink")
	b(-1,7,8,3,2,1,"pearl")
	disc(b,0,18,0,5,2,"red"); disc(b,0,20,0,3,1,"rust")
	b(-4,17,3,9,1,6,"red"); b(0,21,0,1,1,1,"lemon")
end

local function koi(b)
	for x=-5,5 do
		local h=math.floor(math.sqrt(36-x*x)*0.7)
		b(x,5-h,-2,1,2*h+1,5,(x==0 or x==1) and "pearl" or "red")
	end
	for _,s in ipairs({-1,1}) do
		b(3,6,s*3,1,2,1,"ink")
		b(-8,4+2*s,-1,3,3,3,"lemon")
	end
	b(-3,9,0,5,2,1,"lemon")
end

local function tunnel(b)
	-- The clear opening is four world units wide, matching the playable portal.
	for _,s in ipairs({-1,1}) do
		local x=s*13
		b(x-4,0,-13,9,16,26,"stone")
		for y=0,15,4 do b(x-4,y,13,9,1,1,"slate") end
		b(x-5,14,-13,11,2,28,"butter")
		b(x-2,7,14,5,7,2,"ink"); b(x-1,8,16,3,4,1,"lamp")
		for i=0,5 do b(s*(8-i),11+i,8,1,6,6,"pearl") end
		b(5*s,0,13,1,1,24,"chrome")
	end
	for z=14,35,4 do b(-7,0,z,15,1,2,"bark") end
	b(-9,0,-13,18,17,2,"ink")
	b(-17,16,-13,35,5,26,"stone")
	b(-18,20,-14,37,2,29,"leaf")
	b(-8,16,13,17,5,2,"rust")
	b(-4,17,15,9,3,1,"lemon")
	for x=-14,14,7 do puff(b,x,23,-4,6,"fir","leaf") end
end

local function arcadeArch(b)
	-- The pillars sit in the lagoon on opposite sides of the raised fairway.
	for _,s in ipairs({-1,1}) do
		local x=s*13
		b(x-3,0,-3,7,24,7,"biscuit")
		for y=1,23,4 do b(x-3,y,-3,7,1,7,"sand") end
		b(x-4,23,-4,9,2,9,"pearl")
		for i=0,5 do b(x-5+i,25+i,-5+i,11-2*i,1,11-2*i,"red") end
		b(x,31,0,1,6,1,"ink"); b(x+1,35,0,5,2,1,"lemon")
		b(x-1,16,4,3,5,1,"ink"); b(x,17,4,1,3,1,"lamp")
		for i=0,3 do b(s*(9-i),16+i,0,1,6-i,3,"butter") end
	end
	b(-10,20,-2,21,4,5,"sand")
	for x=-8,8,4 do b(x-1,24,-2,3,2,5,"pearl") end
	b(-2,19,3,5,5,1,"teal"); b(-1,20,4,3,3,1,"lamp")
end

local function racer(b,paint)
	b(-6,2,-11,13,2,23,"ink")
	b(-5,4,-10,11,3,21,paint)
	b(-1,7,3,3,1,8,"pearl")
	b(-7,4,10,15,2,3,paint)
	b(-7,8,-11,15,2,3,"ink")
	for _,s in ipairs({-1,1}) do
		b(4*s,5,-10,1,4,2,"chrome")
		b(4*s-1,6,9,3,2,2,"lamp")
		for _,z in ipairs({-7,7}) do
			b(7*s-1,0,z-2,3,6,5,"ink")
			b(8*s,2,z-1,1,2,3,"chrome")
		end
	end
	b(-3,6,-5,7,5,7,"denim")
	b(-3,8,2,7,2,2,"ink")
	puff(b,0,13,-2,4,paint,"pearl")
	b(-3,12,1,7,3,2,"ink")
	b(-2,14,3,4,1,1,"sky")
end

local function popper(b, blue)
	-- Chrome skirt, plunger, illuminated lip and a raised gold chevron.
	for _,ring in ipairs({
		{20,0,3,"ink"}, {19,3,2,"chrome"}, {17,5,3,"slate"}, {15,8,4,"ink"},
		{18,12,2,"chrome"}, {17,14,2,blue and "ocean" or "rust"},
		{15,16,2,blue and "teal" or "red"}, {13,18,1,blue and "sky" or "peach"},
		{12,19,1,blue and "denim" or "ruby"},
	}) do
		disc(b,0,ring[2],0,ring[1],ring[3],ring[4])
	end
	for i=0,3 do
		local w=2+2*i
		b(-w,20,-7+3*i,2*w+1,1,2,"lemon")
	end
	b(-6,20,6,6,1,2,"pearl")
	for _,s in ipairs({-1,1}) do b(16*s,16,-2,1,1,5,"lamp") end
end

local function create(name,parent,visible,rx,height,rz,draw)
	local n=g_scenegraph.new(name,g_region.new(-rx,0,-rz,rx,height,rz),visible,parent)
	local palette,ids=makePalette()
	n:setPalette(palette)
	n:setProperty("collision","false")
	n:setPivot(g_vec3.new(0),false)
	local v=n:volume()
	draw(function(a,h,c,dx,dy,dz,color)
		assert(a>=-rx and a+dx<=rx+1 and h>=0 and h+dy<=height+1 and c>=-rz and c+dz<=rz+1,name)
		g_shape.cube(v,g_ivec3.new(a,h,c),dx,dy,dz,assert(ids[color]))
	end)
	return n
end

function M.buildShared(count)
	for i=1,count do
		local n=create("Golf Placed Bumper "..i,0,false,20,20,20,function(b) popper(b,true) end)
		n:keyFrame(0):setLocalScale(g_vec3.new(1.5/20.5,1.65/21,1.5/20.5))
	end
	-- Keep the water local to the camera so the shadow pass covers only one island.
	local width,depth=64,64
	local ocean=create("Open sea",0,true,width,0,depth,function(b)
		b(-width,0,-depth,2*width,1,2*depth,"deep")
		for i=1,170 do
			local x,z=(i*197)% (2*width-5)-width,(i*113+i*i)% (2*depth)-depth
			b(x,0,z,1+i%3,1,1,"ripple")
		end
	end)
	local frame=ocean:keyFrame(0)
	frame:setLocalScale(g_vec3.new(4,1,4))
	frame:setLocalTranslation(48,-4,36)
end

function M.build(group,index,course,catalog)
	local w,d = catalog.dimensions(course)
	local serial=0
	local function model(name,x,y,z,scale,rx,height,rz,draw,motion,yaw,parent)
		serial=serial+1
		local n=create(name.." "..index.."."..serial,(parent or group):id(),index==1,rx,height,rz,draw)
		n:setProperty("golf_decoration_hole",tostring(index))
		if motion then n:setProperty("golf_motion",motion) end
		local frame=n:keyFrame(0)
		frame:setLocalScale(g_vec3.new(scale))
		frame:setLocalTranslation(x,y,z)
		if yaw then frame:setLocalOrientation(g_quat.rotateY(yaw)) end
		return n
	end
	model("Miniature",w/2,1, d/2,0.5,w+16,40,d+16,function(box)
		shoreline(function(x,y,z,dx,dy,dz,color) box(x-w,y,z-d,dx,dy,dz,color) end,course,index,w,d)
	end)
	local function swim(x,z,rx,rz)
		if course.setting=="garden" then
			model("Water lilies",x,2.5,z,0.2,12,6,8,function(b)
				disc(b,-5,0,0,7,1,"teal"); disc(b,6,0,3,4,1,"leaf")
				for _,s in ipairs({-1,1}) do
					b(-6+s*3,1,-1,3,3,3,"pink"); b(-6,1,s*3-1,3,3,3,"pearl")
				end
				b(-6,1,-1,3,4,3,"lemon")
			end)
		end
		if course.setting=="reef" or course.setting=="garden" then
			model("Leaping koi",x+(course.setting=="reef" and 7 or 0),2.5,z,0.17,8,11,3,koi,"koi",math.pi/2)
		end
		for i=0,2 do
			local n=model(i==0 and "Mallard" or "Duckling",x,2.4,z,i==0 and 0.21 or 0.135,10,14,7,
				function(b) duck(b,i>0) end,"duck")
			n:setProperty("golf_swim",string.format("%.2f %.2f %d",rx,rz,i))
		end
	end
	if course.water then
		local p=course.water
		swim(p.x+p.w/2,p.z+p.d/2,p.w/2-2,p.d/2-3)
	elseif course.pond then
		swim(table.unpack(course.pond))
	end
	for i,kart in ipairs(course.karts or {}) do
		local n=model("Kart",kart.x,kart.y+catalog.surfaceOffset,kart.z,0.2,8,17,13,
			function(b) racer(b,kart.color) end,"kart")
		n:setProperty("golf_kart",tostring(i))
	end
	if course.setting=="fort" then
		model("Gatehouse",course.arch.x,2.5,course.arch.z,0.78,19,37,5,arcadeArch,nil,math.pi/2)
	end
	local top = 3 + catalog.surfaceOffset
	if course.setting=="works" then
		local x,z=course.arch.x,course.arch.z
		model("Steel crossing",x,2.5,z,0.78,9,37,18,function(b)
			for _,s in ipairs({-1,1}) do
				for _,k in ipairs({-6,6}) do
					b(k-1,0,s*15-1,3,33,3,"rust")
					for i=0,30,8 do b(k-1,i,s*15-1,3,2,3,"lemon") end
				end
				b(-8,24,s*15-2,17,2,5,"slate")
			end
			for i=0,2 do
				b(-8,22+5*i,-17,17,1,35,"stone")
				for j=-16,16,2 do b(8,21+5*i,j,1,2,2,j%4==0 and "lemon" or "ink") end
			end
			spectator(b,0,27,5,"lemon")
		end)
		model("Mast",60,2.5,36,0.4,6,42,6,function(b)
			b(-6,0,-6,13,3,13,"slate")
			for _,s in ipairs({-4,4}) do
				for _,k in ipairs({-4,4}) do b(s,3,k,2,39,2,"lemon") end
				for i=0,38 do
					local j=math.abs(i%16-8)-4
					b(j,i+3,s,2,1,2,"peach"); b(s,i+3,j,2,1,2,"peach")
				end
			end
		end)
		model("Tower crane",60,3,36,0.4,38,56,7,function(b)
			b(-10,41,-5,18,8,11,"lemon"); b(-8,43,-5,12,4,11,"denim")
			b(-12,49,-3,51,2,7,"lemon"); b(-12,55,0,51,1,1,"rust")
			for i=-12,38 do b(i,51+math.abs(i%8-4),0,1,1,1,"lemon") end
			b(-12,43,-4,6,7,9,"slate")
			for _,z0 in ipairs({-2,2}) do b(33,22,z0,1,27,1,"ink") end
			b(26,20,-3,13,3,7,"rust")
			b(26,22,-3,13,1,7,"lemon"); b(0,56,0,1,1,1,"lamp")
		end,"crane")
		model("Tracked digger",28,2.5,28,0.3,17,21,8,function(b)
			for _,s in ipairs({-6,6}) do
				b(-11,0,s-2,22,5,5,"ink")
				for i=-9,9,4 do b(i,1,s-2,3,3,5,"slate") end
			end
			b(-11,5,-6,21,4,13,"lemon"); b(-10,9,-5,10,7,11,"denim")
			b(-11,16,-6,12,1,13,"pearl"); b(-8,17,0,2,2,2,"lamp")
			for i=0,12 do b(3+i,8+i,1,3,2,3,"lemon"); b(15,9+i,1,3,1,3,"plank") end
			b(11,6,0,7,5,6,"slate")
		end,"digger")
	elseif course.loop then
		local loop=course.loop
		model("Loop the loop",loop.x,top,loop.z,0.25,44,46,16,function(b)
			for i=0,240 do
				local a=2*math.pi*i/240
				local x,y,z=catalog.loopPoint(loop,a)
				local u=math.floor(4*(x-loop.x)+2*math.sin(a))
				local v=math.max(0,math.floor(4*y-2*math.cos(a)))
				local k=math.floor(4*(z-loop.z))
				b(u,v,k-4,2,2,9,i%40<20 and "red" or "butter")
				for _,s in ipairs({-5,5}) do
					b(u,v,k+s,2,3,1,"ink")
					if i%12==0 then b(u,v+3,k+s,2,1,1,"lamp") end
				end
			end
		end)
	elseif course.scoop then
		model("Kickout",course.scoop.x,top,course.scoop.z,0.125,17,6,17,function(b)
			disc(b,0,0,0,17,2,"ink"); disc(b,0,2,0,16,2,"chrome")
			disc(b,0,4,0,13,1,"lemon"); disc(b,0,5,0,11,1,"ink")
			for i=0,6 do b(3-i,6,i,2,1,1,"lamp"); b(3-i,6,-i,2,1,1,"lamp") end
		end)
	elseif course.setting=="volcano" then
		model("Lava bomb",12,2.5,0,0.32,4,9,4,function(b)
			puff(b,0,4,0,4,"red","lamp")
		end,"lava")
	end
	if course.cup.tunnel then
		model("Summit station",course.cup.x,top,course.cup.z,0.25,21,30,37,tunnel)
	end
	if course.mole then
		local x,z=course.mole.x,course.mole.z
		model("Burrow",x,top+3,z,0.125,16,4,16,function(b)
			disc(b,0,0,0,15,2,"wood"); disc(b,0,2,0,13,2,"bark"); disc(b,0,4,0,10,1,"ink")
		end)
		model("Lookout",x,top+3.6,z,0.125,8,21,9,mole,"peek")
	end
	if course.eight then
		model("Eight ball",course.eight.x,top+3,course.eight.z,0.22,10,21,10,function(b)
			puff(b,0,10,0,10,"ink","ink")
			disc(b,0,20,0,6,1,"pearl")
			for y=-4,4 do
				local stripe=y%4==0
				b(-2,21,y,stripe and 5 or 1,1,1,"ink"); b(2,21,y,1,1,1,"ink")
			end
		end,"eight")
	end
	if course.setting=="station" then
		model("Shore crab",w*0.54,3,d+1,0.19,8,12,5,crab,"crab")
	end
	if course.setting=="regatta" then model("Channel marker",w-12,2.5,d+3,0.25,5,10,5,buoy,"buoy") end
	if course.setting=="station" then
		for i,p in ipairs({{5,9},{12,8},{24,3},{32,3},{41,6},{52,3},{61,3},{87,3},{94,11},{92,31},{89,40},{82,50}}) do
			local h=10+i*7%13
			model("Pine crag",p[1],0,p[2],0.42,11,43,11,function(b)
				for k=-1,1 do
					local y=h-math.abs(k)*4
					b(k*6-3,0,-6,7,y,12,"slate")
					b(k*6-3,y-4,-6,7,5,12,"stone")
					b(k*6-3,y+1,-6,7,2,12,"leaf")
				end
				b(-1,h+3,-1,3,6,3,"bark")
				for j=0,4 do
					local r=6-j
					b(-r,h+7+3*j,-r,2*r+1,3,2*r+1,j==4 and "mint" or j%2==0 and "fir" or "teal")
				end
			end,nil,0.35*math.sin(5*i))
		end
		local train=model("Seaside express",w/2,6,-3,0.27,34,19,7,express,"train")
		for i=1,2 do
			local steam=model("Whistle",14,19,0,1,4,8,4,function(b)
				puff(b,0,4,0,i+1,"pearl","pearl")
			end,"steam",nil,train)
			steam:setProperty("golf_delay",tostring(i/2))
		end
	elseif course.setting=="freight" or course.setting=="regatta" then
		model("Fishing launch",course.setting=="regatta" and w/2 or -3.5,2.25,d/2,0.24,19,24,9,function(b) boat(b,index%2==0 and "denim" or "red") end,"boat",1.57)
	elseif course.setting=="airfield" or course.setting=="alpine" then
		local plane=model("Barnstormer",w/2,14,d/2,0.31,13,16,19,biplane,"plane")
		model("Propeller",14,7,0,1,1,12,1,function(b)
			b(0,0,0,1,13,1,"ink"); b(0,11,0,1,2,1,"pearl"); b(0,0,0,1,2,1,"pearl")
		end,"prop",nil,plane):setPivot(g_vec3.new(0,0.5,0),false)
	end
	for i,bumper in ipairs(course.bumpers or {}) do
		local scale=bumper.radius/20.5
		local n=model("Pop bumper",bumper.x,bumper.y+catalog.surfaceOffset,bumper.z,scale,20,20,20,popper)
		n:setProperty("golf_cushion",tostring(i))
		n:keyFrame(0):setLocalScale(g_vec3.new(scale,1.65/21,scale))
	end
	for i,rail in ipairs(course.springs or {}) do
		local half=math.floor(rail.length*4)
		local n=model("Spring cushion",rail.x,rail.y+catalog.surfaceOffset,rail.z,0.125,half,13,4,function(b)
			b(-half,0,-3,2*half,3,7,"ink"); b(-half,3,-4,2*half,5,9,"red")
			b(-half,8,-3,2*half,2,7,"chrome"); b(-half,10,-2,2*half,2,5,"ruby")
			for x=6-half,half-8,6 do b(x,12,-1,2,1,3,"lamp") end
			for _,x in ipairs({3-half,half-3}) do disc(b,x,10,0,3,3,"ink"); disc(b,x,13,0,1,1,"butter") end
		end,nil,-rail.angle)
		n:setProperty("golf_cushion",tostring(#(course.bumpers or {})+i))
	end
end

return M
